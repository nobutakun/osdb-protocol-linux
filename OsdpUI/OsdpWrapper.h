#pragma once
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN

#include "../OsdpCore/OsdpManager.h"
#include "../OsdpCore/DeviceInfo.h"
#include "../OsdpCore/FileLogger.h"
#include <msclr/marshal_cppstd.h>
#include <vcclr.h>
#include <functional>

using namespace System;
using namespace System::Collections::Generic;

namespace OsdpUI {

// ─── managed mirror of DeviceInfo ────────────────────────────────────────────
public ref class MDeviceInfo {
public:
    int     Address;
    int     BaudRate;
    String^ Status;
    String^ Firmware;
    String^ Vendor;
    String^ SerialNumber;
    int     NumInputs;
    int     NumOutputs;
    int     NumLeds;
    bool    IdentityLoaded;
    bool    CapsLoaded;
    bool    IsUpdatingFirmware;
    int     FwProgress;
    String^ FwStatus;
    List<bool>^ OutputState;
    List<bool>^ InputState;

    MDeviceInfo() {
        OutputState = gcnew List<bool>();
        InputState  = gcnew List<bool>();
        Status        = gcnew String("Found");
        Firmware      = gcnew String("");
        Vendor        = gcnew String("");
        SerialNumber  = gcnew String("");
        FwStatus      = gcnew String("");
    }
};

// ─── managed event ───────────────────────────────────────────────────────────
public ref class MEvent {
public:
    int     Address;
    String^ Type;
    String^ Data;
    String^ Timestamp;
};

// ─── C++/CLI bridge ───────────────────────────────────────────────────────────
ref class OsdpWrapper;  // forward declaration — 'public' not allowed here

// Native callback bridge — holds managed OsdpWrapper^ via gcroot<>.
// Methods defined after OsdpWrapper so they can use the complete type.
// std::bind (not lambdas) is used in managed methods to avoid C3923.
struct OsdpCallbackBridge {
    gcroot<OsdpWrapper^> m_self;

    void OnStatus(int addr, DeviceStatus s);
    void OnEvent(const OsdpEvent& ev);
    void OnScanProgress(const ScanProgress& p);
    void OnScanComplete();
    void OnFwProgress(int addr, int pct, const std::string& st);
};

public ref class OsdpWrapper {
public:
    delegate void StatusChangedDel(int address, String^ status);
    delegate void OsdpEventDel(MEvent^ ev);
    delegate void ScanProgressDel(int current, int from, int to, List<int>^ found);
    delegate void ScanCompleteDel();
    delegate void FwProgressDel(int address, int pct, String^ status);

    event StatusChangedDel^ StatusChanged;
    event OsdpEventDel^     OsdpEventArrived;
    event ScanProgressDel^  ScanProgress;
    event ScanCompleteDel^  ScanComplete;
    event FwProgressDel^    FwProgress;

    OsdpWrapper() {
        m_mgr    = new OsdpManager();
        m_bridge = new OsdpCallbackBridge();
        m_bridge->m_self = this;

        // Copy native ptr to stack before std::bind — GC-heap members can't bind by reference
        using namespace std::placeholders;
        OsdpCallbackBridge* br = m_bridge;
        m_mgr->SetStatusCallback(std::bind(&OsdpCallbackBridge::OnStatus, br, _1, _2));
        m_mgr->SetEventCallback (std::bind(&OsdpCallbackBridge::OnEvent,  br, _1));
    }

    ~OsdpWrapper() { this->!OsdpWrapper(); }
    !OsdpWrapper() {
        if (m_mgr)    { delete m_mgr;    m_mgr    = nullptr; }
        if (m_bridge) { delete m_bridge; m_bridge = nullptr; }
    }

    // ── port ─────────────────────────────────────────────────────────────────
    bool OpenPort(String^ port, int baudRate) {
        return m_mgr->OpenPort(msclr::interop::marshal_as<std::string>(port), baudRate);
    }
    void ClosePort()  { m_mgr->ClosePort(); }
    bool IsPortOpen() { return m_mgr->IsPortOpen(); }

    List<String^>^ ListPorts() {
        auto result = gcnew List<String^>();
        for (auto& p : m_mgr->ListPorts())
            result->Add(gcnew String(p.c_str()));
        return result;
    }

    // ── scan ─────────────────────────────────────────────────────────────────
    void StartScan(int fromAddr, int toAddr) {
        using namespace std::placeholders;
        OsdpCallbackBridge* br = m_bridge;
        m_mgr->StartScan(fromAddr, toAddr,
            std::bind(&OsdpCallbackBridge::OnScanProgress, br, _1),
            std::bind(&OsdpCallbackBridge::OnScanComplete, br));
    }
    void StopScan()   { m_mgr->StopScan(); }
    bool IsScanning() { return m_mgr->IsScanning(); }

    // ── connect / disconnect ──────────────────────────────────────────────────
    bool ConnectDevices(List<MDeviceInfo^>^ list) {
        std::vector<DeviceInfo> devs;
        for each (MDeviceInfo^ d in list) {
            DeviceInfo di;
            di.address  = d->Address;
            di.baudRate = d->BaudRate;
            devs.push_back(di);
        }
        return m_mgr->ConnectDevices(devs);
    }
    void DisconnectAll() { m_mgr->DisconnectAll(); }

    // ── commands ──────────────────────────────────────────────────────────────
    bool SendOutput(int address, int index, bool activate, uint16_t timerCount) {
        return m_mgr->SendOutput(address, index, activate, timerCount);
    }
    bool SendLed(int address, int led, uint8_t r, uint8_t g, uint8_t b, bool blink) {
        return m_mgr->SendLed(address, led, r, g, b, blink, 500, 500);
    }
    bool SendBuzzer(int address, uint8_t tone, uint16_t onMs, uint16_t offMs, uint8_t count) {
        return m_mgr->SendBuzzer(address, tone, onMs, offMs, count);
    }
    bool SendRestart(int address) {
        return m_mgr->SendRestart(address);
    }
    bool StartFirmwareUpdate(int address, String^ filePath) {
        using namespace std::placeholders;
        std::string fp = msclr::interop::marshal_as<std::string>(filePath);
        OsdpCallbackBridge* br = m_bridge;
        return m_mgr->StartFirmwareUpdate(address, fp,
            std::bind(&OsdpCallbackBridge::OnFwProgress, br, _1, _2, _3));
    }

    // ── event raise helpers (called from OsdpCallbackBridge) ─────────────────
    void RaiseStatusChanged(int addr, String^ status)                              { StatusChanged(addr, status); }
    void RaiseOsdpEvent(MEvent^ ev)                                                { OsdpEventArrived(ev); }
    void RaiseScanProgress(int c, int f, int t, List<int>^ found)                  { ScanProgress(c, f, t, found); }
    void RaiseScanComplete()                                                       { ScanComplete(); }
    void RaiseFwProgress(int addr, int pct, String^ status)                        { FwProgress(addr, pct, status); }

    // ── queries ───────────────────────────────────────────────────────────────
    List<MDeviceInfo^>^ GetDevices() {
        auto result = gcnew List<MDeviceInfo^>();
        for (auto& d : m_mgr->GetDevices())
            result->Add(ToManaged(d));
        return result;
    }

    MDeviceInfo^ GetDevice(int address) {
        return ToManaged(m_mgr->GetDevice(address));
    }

private:
    OsdpManager*       m_mgr    = nullptr;
    OsdpCallbackBridge* m_bridge = nullptr;

    MDeviceInfo^ ToManaged(const DeviceInfo& d) {
        auto m          = gcnew MDeviceInfo();
        m->Address      = d.address;
        m->BaudRate     = d.baudRate;
        m->Status       = gcnew String(DeviceStatusStr(d.status));
        m->Firmware     = gcnew String(d.firmwareStr.c_str());
        m->Vendor       = gcnew String(d.vendorStr.c_str());
        m->SerialNumber = d.identityLoaded
                          ? gcnew String(std::to_string(d.identity.serialNumber).c_str())
                          : gcnew String("");
        m->NumInputs    = d.pdCapabilities.numInputs;
        m->NumOutputs   = d.pdCapabilities.numOutputs;
        m->NumLeds      = d.pdCapabilities.numLeds;
        m->IdentityLoaded      = d.identityLoaded;
        m->CapsLoaded          = d.capsLoaded;
        m->IsUpdatingFirmware  = d.isUpdatingFirmware;
        m->FwProgress          = d.fwUpdateProgress;
        m->FwStatus    = gcnew String(d.fwUpdateStatus.c_str());
        for (bool b : d.outputState) m->OutputState->Add(b);
        for (bool b : d.inputState)  m->InputState->Add(b);
        return m;
    }
};

// ─── OsdpCallbackBridge method definitions (after OsdpWrapper is complete) ───

inline void OsdpCallbackBridge::OnStatus(int addr, DeviceStatus s) {
    LogWriteFmt("Bridge::OnStatus addr=%d status=%d", addr, (int)s);
    try {
        OsdpWrapper^ w = m_self;
        w->RaiseStatusChanged(addr, gcnew String(DeviceStatusStr(s)));
        LogWriteFmt("Bridge::OnStatus addr=%d — RaiseStatusChanged returned", addr);
    } catch (Exception^ ex) {
        std::string msg = msclr::interop::marshal_as<std::string>(ex->ToString());
        LogWriteFmt("Bridge::OnStatus EXCEPTION: %s", msg.c_str());
    }
}

inline void OsdpCallbackBridge::OnEvent(const OsdpEvent& ev) {
    LogWriteFmt("Bridge::OnEvent addr=%d type=%s", ev.address, ev.type.c_str());
    try {
        auto me       = gcnew MEvent();
        me->Address   = ev.address;
        me->Type      = gcnew String(ev.type.c_str());
        me->Data      = gcnew String(ev.data.c_str());
        me->Timestamp = gcnew String(ev.timestamp.c_str());
        OsdpWrapper^ w = m_self;
        w->RaiseOsdpEvent(me);
    } catch (Exception^ ex) {
        std::string msg = msclr::interop::marshal_as<std::string>(ex->ToString());
        LogWriteFmt("Bridge::OnEvent EXCEPTION: %s", msg.c_str());
    }
}

inline void OsdpCallbackBridge::OnScanProgress(const ScanProgress& p) {
    try {
        auto found = gcnew List<int>();
        for (int a : p.foundAddresses) found->Add(a);
        OsdpWrapper^ w = m_self;
        w->RaiseScanProgress(p.currentAddress, p.fromAddress, p.toAddress, found);
    } catch (Exception^ ex) {
        std::string msg = msclr::interop::marshal_as<std::string>(ex->ToString());
        LogWriteFmt("Bridge::OnScanProgress EXCEPTION: %s", msg.c_str());
    }
}

inline void OsdpCallbackBridge::OnScanComplete() {
    LogWrite("Bridge::OnScanComplete");
    try {
        OsdpWrapper^ w = m_self;
        w->RaiseScanComplete();
    } catch (Exception^ ex) {
        std::string msg = msclr::interop::marshal_as<std::string>(ex->ToString());
        LogWriteFmt("Bridge::OnScanComplete EXCEPTION: %s", msg.c_str());
    }
}

inline void OsdpCallbackBridge::OnFwProgress(int addr, int pct, const std::string& st) {
    LogWriteFmt("Bridge::OnFwProgress addr=%d pct=%d status=%s", addr, pct, st.c_str());
    try {
        OsdpWrapper^ w = m_self;
        w->RaiseFwProgress(addr, pct, gcnew String(st.c_str()));
    } catch (Exception^ ex) {
        std::string msg = msclr::interop::marshal_as<std::string>(ex->ToString());
        LogWriteFmt("Bridge::OnFwProgress EXCEPTION: %s", msg.c_str());
    }
}

} // namespace OsdpUI
