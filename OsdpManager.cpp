#ifdef _WIN32
    #include "pch.h"
    #include "SerialChannel.h"
#else
    #include "pch_linux.h"
    #include "SerialChannel_linux.h"
#endif
#include "OsdpManager.h"
#include "FileLogger.h"
#include <osdp.h>

// ─── Impl struct (all threading/OS types live here, never in the header) ────

struct OsdpManager::Impl {
    SerialChannel           m_channel;
    osdp_t*                 m_ctx           = nullptr;
    struct osdp_channel     m_connChannel   = {};
    std::vector<DeviceInfo> m_devices;
    std::map<int, int>      m_addrToIndex;
    std::mutex              m_mutex;
    std::thread             m_refreshThread;
    std::atomic<bool>       m_running{false};
    std::atomic<bool>       m_scanning{false};
    std::atomic<bool>       m_stopScan{false};

    OsdpManager::StatusCallback m_statusCb;
    OsdpManager::EventCallback  m_eventCb;

    struct FwState {
        bool                             active      = false;
        int                              address     = 0;
        int                              pdIndex     = 0;
        std::vector<uint8_t>             fileData;
        OsdpManager::FwProgressCb        progressCb;
        OsdpManager::Impl*               impl        = nullptr;
        int                              lastPct     = -1;  // last pct fired to avoid duplicate events
    } m_fwState;

    // ── Pending command queue ────────────────────────────────────────────────
    // UI thread pushes UserCmd here (guarded by m_mutex).
    // Refresh thread drains into m_submittedCmds (stable std::list addresses)
    // and calls osdp_cp_submit_command — keeping the cmd alive until libosdp
    // processes it (raw-pointer intrusive queue; must NOT be stack-allocated).
    struct UserCmd {
        int      pdIndex;
        osdp_cmd cmd;
    };
    struct SubmittedCmd {
        osdp_cmd cmd;   // stable addr — libosdp holds &cmd.node until osdp_cp_teardown
    };
    std::deque<UserCmd>    m_pendingUserCmds;  // guarded by m_mutex
    std::list<SubmittedCmd> m_submittedCmds;   // refresh thread only — stable addresses
};

// ─── file-scope helpers ───────────────────────────────────────────────────────

static std::string Timestamp() {
    auto t = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm tm{};
    localtime_s(&tm, &t);
    char buf[20];
    strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &tm);
    return buf;
}

static bool CheckBit(const uint8_t* mask, int index) {
    return (mask[index / 8] >> (index % 8)) & 0x01;
}

// ─── channel callbacks ────────────────────────────────────────────────────────

static int ChanSend(void* data, uint8_t* buf, int len) {
    return static_cast<SerialChannel*>(data)->Send(buf, len);
}
static int ChanRecv(void* data, uint8_t* buf, int maxLen) {
    return static_cast<SerialChannel*>(data)->Recv(buf, maxLen);
}
static void ChanFlush(void* data) {
    static_cast<SerialChannel*>(data)->Flush();
}

static struct osdp_channel MakeChannel(OsdpManager::Impl* impl) {
    struct osdp_channel ch = {};
    ch.data  = &impl->m_channel;
    ch.recv  = ChanRecv;
    ch.send  = ChanSend;
    ch.flush = ChanFlush;
    return ch;
}

// ─── command completion callback ──────────────────────────────────────────────

static void OnCmdComplete(void* arg, int pdIdx, const struct osdp_cmd* cmd,
                          osdp_completion_status status) {
    if (!cmd) return;
    auto* impl = static_cast<OsdpManager::Impl*>(arg);

    if (cmd->id == OSDP_CMD_OUTPUT && status == OSDP_COMPLETION_FAILED) {
        int outputNo = cmd->output.output_no;
        std::lock_guard<std::mutex> lk(impl->m_mutex);
        for (auto& dev : impl->m_devices) {
            if (dev.pdIndex == pdIdx &&
                outputNo < (int)dev.outputState.size()) {
                // Revert optimistic update: code 2 attempted ON → revert OFF; code 1 attempted OFF → revert ON
                bool reverted = (cmd->output.control_code == 1);
                dev.outputState[outputNo] = reverted;
                LogWriteFmt("OnCmdComplete: OUTPUT FAILED pdIdx=%d out=%d code=%d — reverted to %d",
                            pdIdx, outputNo, cmd->output.control_code, (int)reverted);
                break;
            }
        }
    }

    if (cmd->id == OSDP_CMD_FILE_TX) {
        // FwClose already determined and reported the outcome (success vs. Failed).
        // Just log for diagnostic purposes.
        LogWriteFmt("OnCmdComplete: FILE_TX pdIdx=%d status=%d", pdIdx, (int)status);
    }
}

// ─── event callback ───────────────────────────────────────────────────────────

static int OnEvent(void* arg, int pdIndex, struct osdp_event* ev) {
    auto* impl = static_cast<OsdpManager::Impl*>(arg);
    int address = -1;
    {
        std::lock_guard<std::mutex> lk(impl->m_mutex);
        for (auto& kv : impl->m_addrToIndex)
            if (kv.second == pdIndex) { address = kv.first; break; }
    }
    if (address < 0 || !impl->m_eventCb) return 0;

    OsdpEvent oev;
    oev.address   = address;
    oev.timestamp = Timestamp();

    switch (ev->type) {
    case OSDP_EVENT_CARDREAD: {
        auto& cr = ev->cardread;
        std::ostringstream ss;
        ss << "Format:" << (int)cr.format << " Bits:" << (int)cr.length << " Data:";
        for (int i = 0; i < (cr.length + 7) / 8; ++i)
            ss << std::hex << std::setw(2) << std::setfill('0') << (int)cr.data[i];
        oev.type = "CardRead";
        oev.data = ss.str();
        break;
    }
    case OSDP_EVENT_KEYPRESS: {
        auto& kp = ev->keypress;
        std::string s;
        for (int i = 0; i < kp.length; ++i) s += (char)kp.data[i];
        oev.type = "Keypress";
        oev.data = s;
        break;
    }
    case OSDP_EVENT_MFGREP:
        oev.type = "MfgReport";
        oev.data = "";
        break;
    case OSDP_EVENT_STATUS: {
        auto& sr = ev->status;
        std::vector<std::pair<int,bool>> inputChanges;
        {
            std::lock_guard<std::mutex> lk2(impl->m_mutex);
            for (auto& dev : impl->m_devices) {
                if (dev.address != address) continue;
                if (sr.type == OSDP_STATUS_REPORT_INPUT) {
                    if ((int)dev.inputState.size() < sr.nr_entries)
                        dev.inputState.resize(sr.nr_entries, false);
                    for (int i = 0; i < sr.nr_entries; ++i) {
                        bool newVal = (sr.report[i] != 0);
                        if (newVal != dev.inputState[i])
                            inputChanges.push_back({i, newVal});
                        dev.inputState[i] = newVal;
                    }
                } else if (sr.type == OSDP_STATUS_REPORT_OUTPUT) {
                    if ((int)dev.outputState.size() < sr.nr_entries)
                        dev.outputState.resize(sr.nr_entries, false);
                    for (int i = 0; i < sr.nr_entries; ++i) {
                        bool newVal = (sr.report[i] != 0);
                        if (newVal != dev.outputState[i])
                            inputChanges.push_back({i + 1000, newVal}); // 1000+ = output index
                        dev.outputState[i] = newVal;
                    }
                }
                break;
            }
        }
        // Fire event for each changed input so UI can log it
        if (impl->m_eventCb && !inputChanges.empty()) {
            for (auto& ch : inputChanges) {
                bool isOutput = (ch.first >= 1000);
                int  idx      = isOutput ? ch.first - 1000 : ch.first;
                OsdpEvent oev;
                oev.address   = address;
                oev.timestamp = Timestamp();
                oev.type      = isOutput ? "Output" : "Input";
                oev.data      = (isOutput ? "OUT-" : "IN-") + std::to_string(idx)
                              + ": " + (ch.second ? (isOutput ? "ON" : "ACTIVE")
                                                  : (isOutput ? "OFF" : "INACTIVE"));
                impl->m_eventCb(oev);
                LogWriteFmt("%sEvent: addr=%d %s-%d %s",
                            isOutput ? "Output" : "Input", address,
                            isOutput ? "OUT" : "IN", idx,
                            ch.second ? "ON/ACTIVE" : "OFF/INACTIVE");
            }
        }
        return 0;
    }
    default:
        oev.type = "Unknown";
        break;
    }

    impl->m_eventCb(oev);
    return 0;
}

// ─── firmware file callbacks ──────────────────────────────────────────────────

static int FwOpen(void* arg, int /*fileId*/, int* size) {
    auto* st = static_cast<OsdpManager::Impl::FwState*>(arg);
    *size = (int)st->fileData.size();
    st->lastPct = -1;
    LogWriteFmt("FwOpen: addr=%d fileSize=%d bytes", st->address, *size);
    if (st->impl) {
        std::lock_guard<std::mutex> lk(st->impl->m_mutex);
        for (auto& dev : st->impl->m_devices)
            if (dev.address == st->address) {
                dev.isUpdatingFirmware = true;
                dev.fwUpdateProgress   = 0;
                dev.fwUpdateStatus     = "Preparing";
                break;
            }
    }
    if (st->progressCb) st->progressCb(st->address, 0, "Preparing");
    if (st->impl && st->impl->m_eventCb) {
        OsdpEvent oev;
        oev.address   = st->address;
        oev.timestamp = Timestamp();
        oev.type      = "Firmware";
        oev.data      = "Update started (" + std::to_string(*size) + " bytes)";
        st->impl->m_eventCb(oev);
    }
    return 0;
}

static int FwRead(void* arg, void* buf, int size, int offset) {
    auto* st = static_cast<OsdpManager::Impl::FwState*>(arg);
    if (offset >= (int)st->fileData.size()) return 0;
    int avail = (int)st->fileData.size() - offset;
    int n     = std::min(size, avail);
    memcpy(buf, st->fileData.data() + offset, n);
    // Log every call so we can see real offset/n — progress is polled by osdp_get_file_tx_status
    LogWriteFmt("FwRead: addr=%d offset=%d request=%d n=%d fileSize=%zu",
                st->address, offset, size, n, st->fileData.size());
    return n;
}

static int FwClose(void* arg) {
    auto* st = static_cast<OsdpManager::Impl::FwState*>(arg);

    // At this point file_transition_done has NOT yet called file_state_reset,
    // so f->state is still INPROG and f->offset/f->size are valid.
    // osdp_get_file_tx_status returning offset >= size means full success.
    bool success = false;
    if (st->impl && st->impl->m_ctx) {
        int size = 0, offset = 0;
        if (osdp_get_file_tx_status(st->impl->m_ctx, st->pdIndex, &size, &offset) == 0)
            success = (size > 0 && offset >= size);
    }

    const char* outcome = success ? "Done"    : "Failed";
    int         pct     = success ? 100       : -1;
    LogWriteFmt("FwClose: addr=%d — %s", st->address, outcome);

    if (st->impl) {
        std::lock_guard<std::mutex> lk(st->impl->m_mutex);
        for (auto& dev : st->impl->m_devices)
            if (dev.address == st->address) {
                dev.isUpdatingFirmware = false;
                dev.fwUpdateProgress   = success ? 100 : 0;
                dev.fwUpdateStatus     = outcome;
                break;
            }
    }
    if (st->progressCb) st->progressCb(st->address, pct, outcome);
    if (st->impl && st->impl->m_eventCb) {
        OsdpEvent oev;
        oev.address   = st->address;
        oev.timestamp = Timestamp();
        oev.type      = "Firmware";
        oev.data      = success ? "Update complete — device restarting"
                                : "Update FAILED";
        st->impl->m_eventCb(oev);
    }
    st->active = false;
    return 0;
}

// ─── SEH wrappers ─────────────────────────────────────────────────────────────
// __try/__except cannot coexist with C++ destructors in the same scope,
// so these must be plain functions with no local C++ objects.

static DWORD SafeOsdpRefresh(osdp_t* ctx) {
    __try   { osdp_cp_refresh(ctx); return 0; }
    __except(EXCEPTION_EXECUTE_HANDLER) { return GetExceptionCode(); }
}

static DWORD SafeGetStatusMask(osdp_t* ctx, uint8_t* mask) {
    __try   { osdp_get_status_mask(ctx, mask); return 0; }
    __except(EXCEPTION_EXECUTE_HANDLER) { return GetExceptionCode(); }
}

// ─── ctor / dtor ──────────────────────────────────────────────────────────────

OsdpManager::OsdpManager() : m_pImpl(new Impl()) {}

OsdpManager::~OsdpManager() {
    StopScan();
    DisconnectAll();
    ClosePort();
    delete m_pImpl;
}

// ─── port ─────────────────────────────────────────────────────────────────────

bool OsdpManager::OpenPort(const std::string& portName, int baudRate) {
    return m_pImpl->m_channel.Open(portName, baudRate);
}
void OsdpManager::ClosePort() { m_pImpl->m_channel.Close(); }
bool OsdpManager::IsPortOpen() const { return m_pImpl->m_channel.IsOpen(); }
std::vector<std::string> OsdpManager::ListPorts() { return SerialChannel::ListPorts(); }

void OsdpManager::SetStatusCallback(StatusCallback cb) { m_pImpl->m_statusCb = cb; }
void OsdpManager::SetEventCallback(EventCallback   cb) { m_pImpl->m_eventCb  = cb; }

// ─── scan ─────────────────────────────────────────────────────────────────────

void OsdpManager::StartScan(int fromAddr, int toAddr,
                             ScanProgressCb progressCb, ScanCompleteCb doneCb) {
    if (m_pImpl->m_scanning.load()) return;
    m_pImpl->m_stopScan = false;
    m_pImpl->m_scanning = true;
    std::thread([this, fromAddr, toAddr,
                 progressCb = std::move(progressCb),
                 doneCb     = std::move(doneCb)]() mutable {
        ScanLoop(fromAddr, toAddr, std::move(progressCb), std::move(doneCb));
    }).detach();
}

void OsdpManager::StopScan() { m_pImpl->m_stopScan = true; }
bool OsdpManager::IsScanning() const { return m_pImpl->m_scanning.load(); }

void OsdpManager::ScanLoop(int from, int to,
                            ScanProgressCb progressCb, ScanCompleteCb doneCb) {
    ScanProgress prog;
    prog.fromAddress = from;
    prog.toAddress   = to;

    for (int addr = from; addr <= to && !m_pImpl->m_stopScan; ++addr) {
        prog.currentAddress = addr;
        if (progressCb) progressCb(prog);

        struct osdp_channel ch = MakeChannel(m_pImpl);

        osdp_pd_info_t info = {};
        info.name      = "scan";
        info.baud_rate = m_pImpl->m_channel.GetBaudRate();
        info.address   = addr;
        info.flags     = 0;

        osdp_t* ctx = osdp_cp_setup(&ch, 1, &info);
        if (!ctx) { Sleep(10); continue; }

        bool found = false;
        uint8_t bitmask[16] = {};
        for (int i = 0; i < 40 && !m_pImpl->m_stopScan; ++i) {
            osdp_cp_refresh(ctx);
            osdp_get_status_mask(ctx, bitmask);
            if (CheckBit(bitmask, 0)) { found = true; break; }
            Sleep(50);
        }
        osdp_cp_teardown(ctx);
        m_pImpl->m_channel.Flush();

        if (found) {
            prog.foundAddresses.push_back(addr);
            if (progressCb) progressCb(prog);
        }
    }

    m_pImpl->m_scanning = false;
    if (doneCb) doneCb();
}

// ─── connect / disconnect ─────────────────────────────────────────────────────

bool OsdpManager::ConnectDevices(const std::vector<DeviceInfo>& devices) {
    LogWriteFmt("ConnectDevices: called with %d device(s)", (int)devices.size());

    // Stop any in-progress scan — it shares the serial channel
    m_pImpl->m_stopScan = true;
    int waitMs = 0;
    while (m_pImpl->m_scanning.load()) { Sleep(20); waitMs += 20; }
    LogWriteFmt("ConnectDevices: scan stopped (waited %d ms)", waitMs);

    DisconnectAll();
    m_pImpl->m_channel.Flush();  // discard stale bytes from previous session
    if (devices.empty()) { LogWrite("ConnectDevices: device list empty, abort"); return false; }

    std::vector<osdp_pd_info_t> infos;
    {
        std::lock_guard<std::mutex> lk(m_pImpl->m_mutex);
        m_pImpl->m_devices.clear();
        m_pImpl->m_addrToIndex.clear();

        for (int i = 0; i < (int)devices.size(); ++i) {
            DeviceInfo dev = devices[i];
            dev.pdIndex    = i;
            dev.status     = DeviceStatus::Connecting;

            osdp_pd_info_t info = {};
            info.name      = "PD";
            info.baud_rate = dev.baudRate;
            info.address   = dev.address;
            info.flags     = 0;

            LogWriteFmt("ConnectDevices: adding addr=%d baud=%d pdIndex=%d", dev.address, dev.baudRate, i);
            infos.push_back(info);
            m_pImpl->m_devices.push_back(dev);
            m_pImpl->m_addrToIndex[dev.address] = i;
        }
    }

    m_pImpl->m_connChannel = MakeChannel(m_pImpl);
    LogWrite("ConnectDevices: calling osdp_cp_setup...");
    m_pImpl->m_ctx = osdp_cp_setup(&m_pImpl->m_connChannel,
                                   (int)infos.size(), infos.data());
    if (!m_pImpl->m_ctx) {
        LogWrite("ConnectDevices: osdp_cp_setup returned NULL — FAILED");
        return false;
    }
    LogWrite("ConnectDevices: osdp_cp_setup OK");

    osdp_cp_set_event_callback(m_pImpl->m_ctx, OnEvent, m_pImpl);
    osdp_cp_set_command_completion_callback(m_pImpl->m_ctx, OnCmdComplete, m_pImpl);

    m_pImpl->m_running = true;
    m_pImpl->m_refreshThread = std::thread([this]() { RefreshLoop(); });
    LogWrite("ConnectDevices: refresh thread started");
    return true;
}

void OsdpManager::TeardownCtx() {
    LogWrite("TeardownCtx: stopping refresh thread...");
    m_pImpl->m_running = false;
    if (m_pImpl->m_refreshThread.joinable()) m_pImpl->m_refreshThread.join();
    LogWrite("TeardownCtx: thread joined");
    if (m_pImpl->m_ctx) {
        LogWrite("TeardownCtx: osdp_cp_teardown...");
        osdp_cp_teardown(m_pImpl->m_ctx);
        m_pImpl->m_ctx = nullptr;
        LogWrite("TeardownCtx: done");
    }
}

void OsdpManager::DisconnectAll() {
    TeardownCtx();
    std::lock_guard<std::mutex> lk(m_pImpl->m_mutex);
    m_pImpl->m_devices.clear();
    m_pImpl->m_addrToIndex.clear();
    m_pImpl->m_pendingUserCmds.clear();
    m_pImpl->m_submittedCmds.clear();  // refresh thread already stopped
}

// ─── refresh loop ─────────────────────────────────────────────────────────────

void OsdpManager::RefreshLoop() {
    LogWrite("RefreshLoop: started");
    int tick = 0, loopN = 0;
    while (m_pImpl->m_running.load()) {
        if (m_pImpl->m_ctx) {
            DWORD seh = SafeOsdpRefresh(m_pImpl->m_ctx);
            if (seh != 0) {
                LogWriteFmt("RefreshLoop: osdp_cp_refresh SEH 0x%08X at loop %d — stopping", seh, loopN);
                m_pImpl->m_running = false;
                break;
            }

            // Drain pending commands: move from shared deque → stable-address list,
            // then call osdp_cp_submit_command from this (the only libosdp) thread.
            std::vector<std::pair<int, osdp_cmd*>> toSubmit;
            {
                std::lock_guard<std::mutex> lk(m_pImpl->m_mutex);
                while (!m_pImpl->m_pendingUserCmds.empty()) {
                    Impl::SubmittedCmd sc;
                    sc.cmd    = m_pImpl->m_pendingUserCmds.front().cmd;
                    int pdIdx = m_pImpl->m_pendingUserCmds.front().pdIndex;
                    m_pImpl->m_submittedCmds.push_back(std::move(sc));
                    m_pImpl->m_pendingUserCmds.pop_front();
                    toSubmit.push_back({pdIdx, &m_pImpl->m_submittedCmds.back().cmd});
                }
            }
            for (auto& kv : toSubmit) {
                int r = osdp_cp_submit_command(m_pImpl->m_ctx, kv.first, kv.second);
                LogWriteFmt("RefreshLoop: submit cmd pdIdx=%d type=%d ret=%d", kv.first, (int)kv.second->id, r);
            }
            // NOTE: m_submittedCmds entries are NOT retired here.
            // libosdp holds a raw pointer into each cmd._node (intrusive list) until
            // osdp_cp_refresh dequeues it. Freeing early → dangling ptr → BUG()→exit().
            // The list is cleared in DisconnectAll(), after osdp_cp_teardown() releases
            // all internal state.

            // Poll firmware transfer progress using libosdp's own f->offset / f->size.
            // FwRead's offset parameter is unreliable for percentage (can report 0%
            // if chunks are small relative to file size). This gives the ground truth.
            if (m_pImpl->m_fwState.active) {
                int fwSize = 0, fwOffset = 0;
                int fwPdIdx = m_pImpl->m_fwState.pdIndex;
                if (osdp_get_file_tx_status(m_pImpl->m_ctx, fwPdIdx, &fwSize, &fwOffset) == 0
                    && fwSize > 0) {
                    int pct = (int)(((int64_t)fwOffset * 100) / fwSize);
                    OsdpManager::FwProgressCb cb;
                    int addr = -1;
                    {
                        std::lock_guard<std::mutex> lk(m_pImpl->m_mutex);
                        if (m_pImpl->m_fwState.lastPct != pct) {
                            m_pImpl->m_fwState.lastPct = pct;
                            for (auto& dev : m_pImpl->m_devices) {
                                if (dev.pdIndex == fwPdIdx) {
                                    dev.fwUpdateProgress = pct;
                                    dev.fwUpdateStatus   = "Transferring";
                                    addr = dev.address;
                                    break;
                                }
                            }
                        }
                        cb = m_pImpl->m_fwState.progressCb;
                    }
                    if (addr >= 0 && cb)
                        cb(addr, pct, "Transferring");
                }
            }

            try {
                CheckAndUpdateStatus();
            } catch (const std::exception& ex) {
                LogWriteFmt("RefreshLoop: CheckAndUpdateStatus exception: %s", ex.what());
            } catch (...) {
                LogWriteFmt("RefreshLoop: CheckAndUpdateStatus unknown exception at loop %d", loopN);
            }

            tick++;
        }
        loopN++;
        Sleep(5);
    }
    LogWrite("RefreshLoop: exiting");
}

void OsdpManager::CheckAndUpdateStatus() {
    uint8_t mask[16] = {};
    DWORD seh = SafeGetStatusMask(m_pImpl->m_ctx, mask);
    if (seh != 0) {
        LogWriteFmt("CheckAndUpdateStatus: osdp_get_status_mask SEH 0x%08X", seh);
        return;
    }

    struct Update { int address; DeviceStatus status; };
    std::vector<Update>    updates;
    std::vector<OsdpEvent> statusEvents;

    {
        std::lock_guard<std::mutex> lk(m_pImpl->m_mutex);
        for (auto& dev : m_pImpl->m_devices) {
            bool online = CheckBit(mask, dev.pdIndex);
            DeviceStatus next = online ? DeviceStatus::Online : DeviceStatus::Offline;

            // Grace period: libosdp needs several ticks to exchange INIT/ID/CAP
            // with a newly connected PD. Suppress the Offline flicker by waiting
            // up to ~3 s (60 ticks × 50 ms) before declaring Offline.
            if (online) {
                dev.connectingTicks = 0;
            } else if (dev.status == DeviceStatus::Connecting) {
                if (++dev.connectingTicks < 60) continue;
            }

            // Offline transition: clear identity/caps so they reload on reconnect.
            // Keep outputState/inputState — preserves last-known relay state so
            // the toggle direction stays correct while the device is offline.
            if (!online && dev.status == DeviceStatus::Online) {
                LogWriteFmt("CheckStatus: addr=%d went OFFLINE — resetting identity/caps flags", dev.address);
                dev.identityLoaded = false;
                dev.capsLoaded     = false;
            }

            if (dev.status == DeviceStatus::Connecting ||
                dev.status == DeviceStatus::Loading    ||
                dev.status != next)
            {
                if (online && !dev.identityLoaded) {
                    LogWriteFmt("CheckStatus: addr=%d online, loading device info...", dev.address);
                    dev.status = DeviceStatus::Loading;
                    updates.push_back({dev.address, DeviceStatus::Loading});
                    LoadDeviceInfo(dev);
                    LogWriteFmt("CheckStatus: addr=%d LoadDeviceInfo done (identityLoaded=%d capsLoaded=%d)",
                                dev.address, dev.identityLoaded, dev.capsLoaded);

                    // Sync device output state: send OUTPUT OFF for every output so the
                    // physical device matches the CP's all-false initial state. Without
                    // this, a device that retains output state across resets would be
                    // out of sync with what the UI shows.
                    for (int i = 0; i < dev.pdCapabilities.numOutputs; ++i) {
                        Impl::UserCmd uc;
                        uc.pdIndex = dev.pdIndex;
                        uc.cmd = {};
                        uc.cmd.id = OSDP_CMD_OUTPUT;
                        uc.cmd.output.output_no    = i;
                        uc.cmd.output.control_code = 1;  // 1 = permanent OFF
                        uc.cmd.output.timer_count   = 0;  // sync: permanent OFF
                        m_pImpl->m_pendingUserCmds.push_back(std::move(uc));
                    }
                    if (dev.pdCapabilities.numOutputs > 0)
                        LogWriteFmt("CheckStatus: addr=%d queued %d OUTPUT OFF for sync",
                                    dev.address, dev.pdCapabilities.numOutputs);
                }
                if (dev.status != next) {
                    LogWriteFmt("CheckStatus: addr=%d status %d -> %d", dev.address, (int)dev.status, (int)next);
                    DeviceStatus prev = dev.status;
                    dev.status = next;
                    updates.push_back({dev.address, next});
                    // Fire connect/disconnect events for major transitions
                    if (next == DeviceStatus::Online ||
                        (prev == DeviceStatus::Online && next == DeviceStatus::Offline)) {
                        OsdpEvent oev;
                        oev.address   = dev.address;
                        oev.timestamp = Timestamp();
                        oev.type      = (next == DeviceStatus::Online) ? "Connected" : "Disconnected";
                        oev.data      = (next == DeviceStatus::Online) ? "Device came online"
                                                                       : "Device went offline";
                        statusEvents.push_back(oev);
                    }
                }
            }
        }
    }

    // Fire callbacks outside the lock — they cross into managed/UI code
    if (m_pImpl->m_statusCb) {
        for (auto& u : updates) {
            LogWriteFmt("CheckStatus: firing statusCb addr=%d status=%d", u.address, (int)u.status);
            m_pImpl->m_statusCb(u.address, u.status);
            LogWriteFmt("CheckStatus: statusCb addr=%d returned OK", u.address);
        }
    }
    if (m_pImpl->m_eventCb) {
        for (auto& ev : statusEvents)
            m_pImpl->m_eventCb(ev);
    }
}

void OsdpManager::LoadDeviceInfo(DeviceInfo& dev) {
    LogWriteFmt("LoadDeviceInfo: addr=%d pdIndex=%d", dev.address, dev.pdIndex);
    struct osdp_pd_id pid = {};
    if (osdp_cp_get_pd_id(m_pImpl->m_ctx, dev.pdIndex, &pid) == 0) {
        dev.identity.vendorCode      = pid.vendor_code;
        dev.identity.model           = (uint8_t)pid.model;
        dev.identity.version         = (uint8_t)pid.version;
        dev.identity.serialNumber    = pid.serial_number;
        dev.identity.firmwareVersion = pid.firmware_version;

        uint32_t fv = pid.firmware_version;
        std::ostringstream ss;
        ss << (fv >> 16) << "." << ((fv >> 8) & 0xFF) << "." << (fv & 0xFF);
        dev.firmwareStr    = ss.str();
        dev.identityLoaded = true;
    }

    auto queryCap = [&](osdp_pd_cap_function_code_e fc) -> int {
        struct osdp_pd_cap cap = {};
        cap.function_code = fc;
        return (osdp_cp_get_capability(m_pImpl->m_ctx, dev.pdIndex, &cap) == 0)
               ? cap.num_items : 0;
    };

    dev.pdCapabilities.numOutputs = queryCap(OSDP_PD_CAP_OUTPUT_CONTROL);
    dev.pdCapabilities.numInputs  = queryCap(OSDP_PD_CAP_CONTACT_STATUS_MONITORING);
    dev.pdCapabilities.numLeds    = queryCap(OSDP_PD_CAP_READER_LED_CONTROL);
    dev.pdCapabilities.numBuzzers = queryCap(OSDP_PD_CAP_READER_AUDIBLE_OUTPUT);
    dev.pdCapabilities.supportsText = queryCap(OSDP_PD_CAP_READER_TEXT_OUTPUT) > 0;

    uint8_t scMask[16] = {};
    osdp_get_sc_status_mask(m_pImpl->m_ctx, scMask);
    dev.pdCapabilities.supportsSecureChannel = CheckBit(scMask, dev.pdIndex);

    dev.outputState.assign(dev.pdCapabilities.numOutputs, false);
    dev.inputState.assign(dev.pdCapabilities.numInputs,  false);
    dev.capsLoaded = true;

    // Build a readable vendor string from the 3-byte OUI code
    std::ostringstream vs;
    vs << std::hex << std::uppercase << std::setfill('0')
       << std::setw(2) << ((pid.vendor_code >> 16) & 0xFF) << "-"
       << std::setw(2) << ((pid.vendor_code >>  8) & 0xFF) << "-"
       << std::setw(2) << ((pid.vendor_code      ) & 0xFF);
    dev.vendorStr = vs.str();
}

// ─── commands ─────────────────────────────────────────────────────────────────

bool OsdpManager::SendOutput(int address, int idx, bool activate, uint16_t timerCount) {
    if (!m_pImpl->m_ctx) return false;
    std::lock_guard<std::mutex> lk(m_pImpl->m_mutex);
    auto it = m_pImpl->m_addrToIndex.find(address);
    if (it == m_pImpl->m_addrToIndex.end()) return false;

    Impl::UserCmd uc;
    uc.pdIndex                  = it->second;
    uc.cmd                      = {};
    uc.cmd.id                   = OSDP_CMD_OUTPUT;
    uc.cmd.output.output_no     = idx;
    uc.cmd.output.control_code  = activate ? 2 : 1;  // OSDP spec: 2=permanent ON, 1=permanent OFF
    uc.cmd.output.timer_count   = timerCount;

    //for (auto& dev : m_pImpl->m_devices)
        //if (dev.address == address && idx < (int)dev.outputState.size())
           // dev.outputState[idx] = activate;

    m_pImpl->m_pendingUserCmds.push_back(std::move(uc));
    LogWriteFmt("SendOutput: addr=%d idx=%d activate=%d queued", address, idx, (int)activate);
    return true;
}

bool OsdpManager::SendLed(int address, int ledIndex,
                          uint8_t r, uint8_t g, uint8_t b,
                          bool blink, uint16_t onMs, uint16_t offMs) {
    if (!m_pImpl->m_ctx) return false;
    std::lock_guard<std::mutex> lk(m_pImpl->m_mutex);
    auto it = m_pImpl->m_addrToIndex.find(address);
    if (it == m_pImpl->m_addrToIndex.end()) return false;

    uint8_t color = OSDP_LED_COLOR_NONE;
    if (r > 0 && g > 0 && b > 0) color = OSDP_LED_COLOR_WHITE;
    else if (r > 0 && g > 0)     color = OSDP_LED_COLOR_AMBER;
    else if (r > 0 && b > 0)     color = OSDP_LED_COLOR_MAGENTA;
    else if (g > 0 && b > 0)     color = OSDP_LED_COLOR_CYAN;
    else if (r > 0)              color = OSDP_LED_COLOR_RED;
    else if (g > 0)              color = OSDP_LED_COLOR_GREEN;
    else if (b > 0)              color = OSDP_LED_COLOR_BLUE;

    Impl::UserCmd uc;
    uc.pdIndex                        = it->second;
    uc.cmd                            = {};
    uc.cmd.id                         = OSDP_CMD_LED;
    uc.cmd.led.reader                 = 0;
    uc.cmd.led.led_number             = (uint8_t)ledIndex;
    uc.cmd.led.temporary.control_code = 2;
    uc.cmd.led.temporary.on_count     = (uint8_t)(onMs  / 100);
    uc.cmd.led.temporary.off_count    = blink ? (uint8_t)(offMs / 100) : 0;
    uc.cmd.led.temporary.on_color     = color;
    uc.cmd.led.temporary.off_color    = OSDP_LED_COLOR_NONE;
    uc.cmd.led.temporary.timer_count  = 100;

    m_pImpl->m_pendingUserCmds.push_back(std::move(uc));
    LogWriteFmt("SendLed: addr=%d led=%d queued", address, ledIndex);
    return true;
}

bool OsdpManager::SendBuzzer(int address, uint8_t tone,
                             uint16_t onMs, uint16_t offMs, uint8_t count) {
    if (!m_pImpl->m_ctx) return false;
    std::lock_guard<std::mutex> lk(m_pImpl->m_mutex);
    auto it = m_pImpl->m_addrToIndex.find(address);
    if (it == m_pImpl->m_addrToIndex.end()) return false;

    Impl::UserCmd uc;
    uc.pdIndex              = it->second;
    uc.cmd                  = {};
    uc.cmd.id               = OSDP_CMD_BUZZER;
    uc.cmd.buzzer.reader    = 0;
    uc.cmd.buzzer.control_code = tone;
    uc.cmd.buzzer.on_count  = (uint8_t)(onMs  / 100);
    uc.cmd.buzzer.off_count = (uint8_t)(offMs / 100);
    uc.cmd.buzzer.rep_count = count;

    m_pImpl->m_pendingUserCmds.push_back(std::move(uc));
    LogWriteFmt("SendBuzzer: addr=%d tone=%d queued", address, (int)tone);
    return true;
}

bool OsdpManager::StartFirmwareUpdate(int address, const std::string& filePath,
                                      FwProgressCb progressCb) {
    LogWriteFmt("StartFirmwareUpdate: addr=%d file='%s'", address, filePath.c_str());
    if (!m_pImpl->m_ctx) {
        LogWrite("StartFirmwareUpdate: FAIL — no OSDP context (not connected)");
        return false;
    }
    auto it = m_pImpl->m_addrToIndex.find(address);
    if (it == m_pImpl->m_addrToIndex.end()) {
        LogWriteFmt("StartFirmwareUpdate: FAIL — addr=%d not in addrToIndex map", address);
        return false;
    }

    // Require device to be online before starting file transfer
    {
        std::lock_guard<std::mutex> lk(m_pImpl->m_mutex);
        for (auto& dev : m_pImpl->m_devices) {
            if (dev.address == address && dev.status != DeviceStatus::Online) {
                LogWriteFmt("StartFirmwareUpdate: FAIL — addr=%d status=%d (not Online)",
                            address, (int)dev.status);
                return false;
            }
        }
    }

    std::ifstream f(filePath, std::ios::binary);
    if (!f) {
        LogWriteFmt("StartFirmwareUpdate: FAIL — cannot open file '%s'", filePath.c_str());
        return false;
    }
    std::vector<uint8_t> data((std::istreambuf_iterator<char>(f)), {});
    if (data.empty()) {
        LogWriteFmt("StartFirmwareUpdate: FAIL — file '%s' is empty", filePath.c_str());
        return false;
    }
    LogWriteFmt("StartFirmwareUpdate: file loaded %zu bytes, pdIndex=%d",
                data.size(), it->second);

    m_pImpl->m_fwState.active     = true;
    m_pImpl->m_fwState.address    = address;
    m_pImpl->m_fwState.pdIndex    = it->second;
    m_pImpl->m_fwState.fileData   = std::move(data);
    m_pImpl->m_fwState.progressCb = std::move(progressCb);
    m_pImpl->m_fwState.impl       = m_pImpl;

    struct osdp_file_ops ops = {};
    ops.arg   = &m_pImpl->m_fwState;
    ops.open  = FwOpen;
    ops.read  = FwRead;
    ops.write = nullptr;
    ops.close = FwClose;
    osdp_file_register_ops(m_pImpl->m_ctx, it->second, &ops);

    Impl::UserCmd uc;
    uc.pdIndex        = it->second;
    uc.cmd            = {};
    uc.cmd.id         = OSDP_CMD_FILE_TX;
    uc.cmd.file_tx.id = 1;
    uc.cmd.file_tx.flags = 0;
    m_pImpl->m_pendingUserCmds.push_back(std::move(uc));
    LogWriteFmt("StartFirmwareUpdate: addr=%d FILE_TX queued", address);
    return true;
}

// Command lifetime note: libosdp's cp_cmd_enqueue stores a raw pointer to
// osdp_cmd._node (intrusive list — does NOT copy the struct). Commands MUST remain
// alive until libosdp dequeues them (i.e. until the next osdp_cp_refresh processes
// them). All Send* functions therefore push a UserCmd to m_pendingUserCmds; the
// refresh thread moves each entry into m_submittedCmds (std::list = stable addresses)
// and calls osdp_cp_submit_command. Entries are retired after 3 s.

bool OsdpManager::SendRestart(int address) {
    if (!m_pImpl->m_ctx) return false;
    std::lock_guard<std::mutex> lk(m_pImpl->m_mutex);
    auto it = m_pImpl->m_addrToIndex.find(address);
    if (it == m_pImpl->m_addrToIndex.end()) return false;

    Impl::UserCmd uc;
    uc.pdIndex              = it->second;
    uc.cmd                  = {};
    uc.cmd.id               = OSDP_CMD_MFG;
    uc.cmd.mfg.vendor_code  = 0x000001UL;  /* our vendor OUI */
    uc.cmd.mfg.data[0]      = 0x01;        /* sub-command: soft reset */
    uc.cmd.mfg.length       = 1;
    m_pImpl->m_pendingUserCmds.push_back(std::move(uc));
    LogWriteFmt("SendRestart: addr=%d MFG-RESET queued", address);
    return true;
}

// ─── queries ──────────────────────────────────────────────────────────────────

std::vector<DeviceInfo> OsdpManager::GetDevices() {
    std::lock_guard<std::mutex> lk(m_pImpl->m_mutex);
    return m_pImpl->m_devices;
}

DeviceInfo OsdpManager::GetDevice(int address) {
    std::lock_guard<std::mutex> lk(m_pImpl->m_mutex);
    for (auto& d : m_pImpl->m_devices)
        if (d.address == address) return d;
    return DeviceInfo{};
}
