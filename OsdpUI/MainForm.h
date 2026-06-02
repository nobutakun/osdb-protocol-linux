#pragma once
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include "OsdpWrapper.h"
#include "DeviceForm.h"

namespace OsdpUI {

using namespace System;
using namespace System::Windows::Forms;
using namespace System::Drawing;
using namespace System::Collections::Generic;
using namespace System::ComponentModel;

public ref class MainForm : public Form {
public:
    MainForm() {
        m_osdp = gcnew OsdpWrapper();
        m_scanFoundAddresses = gcnew List<int>();
        m_connectedDevices   = nullptr;
        m_deviceOfflineTicks = gcnew Dictionary<int,int>();
        InitializeComponent();
        WireEvents();
        RefreshComPorts();
    }

    ~MainForm() {
        m_osdp->DisconnectAll();
        m_osdp->ClosePort();
        delete m_osdp;
        if (components) delete components;
    }

private:
    OsdpWrapper^       m_osdp;
    List<int>^         m_scanFoundAddresses;
    List<MDeviceInfo^>^      m_connectedDevices;   // saved for auto-reconnect
    Dictionary<int,int>^     m_deviceOfflineTicks; // per-device offline tick count (×500ms)

    // ── controls ──────────────────────────────────────────────────────────────
    System::ComponentModel::Container^ components;

    // Scan settings group
    GroupBox^      grpScan;
    ComboBox^      cmbPort;
    Button^        btnRefreshPort;
    ComboBox^      cmbBaud;
    NumericUpDown^ numFrom;
    NumericUpDown^ numTo;
    Button^        btnScan;
    Button^        btnStop;
    ProgressBar^   pbScan;
    Label^         lblScanStatus;

    // Device list
    GroupBox^      grpDevices;
    DataGridView^  grid;
    DataGridViewCheckBoxColumn^ colCheck;
    DataGridViewTextBoxColumn^  colAddr;
    DataGridViewTextBoxColumn^  colStatus;
    DataGridViewTextBoxColumn^  colBaud;
    DataGridViewTextBoxColumn^  colFirmware;
    DataGridViewTextBoxColumn^  colVendor;
    DataGridViewTextBoxColumn^  colInputs;
    DataGridViewTextBoxColumn^  colOutputs;

    Button^ btnConnectSel;
    Button^ btnDisconnectAll;
    Button^ btnSelectAll;
    Button^ btnDeselectAll;

    // Log
    GroupBox^    grpLog;
    RichTextBox^ rtbLog;
    Button^      btnClearLog;

    StatusStrip^ statusStrip;
    ToolStripStatusLabel^ lblStatus;

    // UI update timer
    System::Windows::Forms::Timer^ m_uiTimer;

    // ── Static helpers (lambdas forbidden in managed methods under /clr) ───────
    static void AddLabel(GroupBox^ g, String^ text, int x, int y) {
        auto lbl      = gcnew Label();
        lbl->Text     = text;
        lbl->Location = Point(x, y);
        lbl->AutoSize = true;
        g->Controls->Add(lbl);
    }

    // ── InitializeComponent ───────────────────────────────────────────────────
    void InitializeComponent() {
        components = gcnew System::ComponentModel::Container();
        this->Text            = "OSDP Device Manager v1.3";
        this->Size            = System::Drawing::Size(1100, 720);
        this->MinimumSize     = System::Drawing::Size(900, 600);
        this->StartPosition   = FormStartPosition::CenterScreen;
        this->Font            = gcnew Drawing::Font("Segoe UI", 9.0f);

        // ── Scan Group ────────────────────────────────────────────────────────
        grpScan        = gcnew GroupBox();
        grpScan->Text  = "Scan Settings";
        grpScan->Dock  = DockStyle::Top;
        grpScan->Height = 110;
        grpScan->Padding = System::Windows::Forms::Padding(8);

        AddLabel(grpScan, "COM Port:", 8, 24);
        cmbPort = gcnew ComboBox(); cmbPort->Location = Point(70, 20); cmbPort->Width = 100; cmbPort->DropDownStyle = ComboBoxStyle::DropDownList;
        btnRefreshPort = gcnew Button(); btnRefreshPort->Text = "R"; btnRefreshPort->Location = Point(176, 19); btnRefreshPort->Width = 30;

        AddLabel(grpScan, "Baud Rate:", 220, 24);
        cmbBaud = gcnew ComboBox(); cmbBaud->Location = Point(295, 20); cmbBaud->Width = 90; cmbBaud->DropDownStyle = ComboBoxStyle::DropDownList;
        cmbBaud->Items->AddRange(gcnew array<Object^>{ "9600","19200","38400","57600","115200" });
        cmbBaud->SelectedIndex = 4;  // default 115200

        AddLabel(grpScan, "Address From:", 400, 24);
        numFrom = gcnew NumericUpDown(); numFrom->Location = Point(490, 20); numFrom->Width = 60; numFrom->Minimum = 0; numFrom->Maximum = 7; numFrom->Value = 0;

        AddLabel(grpScan, "To:", 558, 24);
        numTo = gcnew NumericUpDown(); numTo->Location = Point(578, 20); numTo->Width = 60; numTo->Minimum = 0; numTo->Maximum = 7; numTo->Value = 7;

        btnScan = gcnew Button(); btnScan->Text = "Scan"; btnScan->Location = Point(655, 18); btnScan->Width = 70; btnScan->BackColor = Color::SteelBlue; btnScan->ForeColor = Color::White; btnScan->FlatStyle = FlatStyle::Flat;
        btnStop = gcnew Button(); btnStop->Text = "Stop"; btnStop->Location = Point(732, 18); btnStop->Width = 60; btnStop->Enabled = false;

        pbScan = gcnew ProgressBar(); pbScan->Location = Point(8, 55); pbScan->Width = 780; pbScan->Height = 18;
        lblScanStatus = gcnew Label(); lblScanStatus->Location = Point(8, 78); lblScanStatus->AutoSize = true; lblScanStatus->Text = "Ready";

        grpScan->Controls->Add(cmbPort);
        grpScan->Controls->Add(btnRefreshPort);
        grpScan->Controls->Add(cmbBaud);
        grpScan->Controls->Add(numFrom);
        grpScan->Controls->Add(numTo);
        grpScan->Controls->Add(btnScan);
        grpScan->Controls->Add(btnStop);
        grpScan->Controls->Add(pbScan);
        grpScan->Controls->Add(lblScanStatus);

        // ── Device List Group ─────────────────────────────────────────────────
        grpDevices        = gcnew GroupBox();
        grpDevices->Text  = "Devices";
        grpDevices->Dock  = DockStyle::Fill;

        // Grid
        grid = gcnew DataGridView();
        grid->Dock                  = DockStyle::Fill;
        grid->ReadOnly              = false;
        grid->AllowUserToAddRows    = false;
        grid->AllowUserToDeleteRows = false;
        grid->MultiSelect           = true;
        grid->SelectionMode         = DataGridViewSelectionMode::FullRowSelect;
        grid->RowHeadersVisible     = false;
        grid->AutoSizeColumnsMode   = DataGridViewAutoSizeColumnsMode::Fill;
        grid->BackgroundColor       = Color::White;

        colCheck   = gcnew DataGridViewCheckBoxColumn(); colCheck->HeaderText = "";       colCheck->Width = 30; colCheck->FillWeight = 5;
        colAddr    = gcnew DataGridViewTextBoxColumn();  colAddr->HeaderText  = "Address"; colAddr->Width  = 60; colAddr->ReadOnly = true; colAddr->FillWeight = 8;
        colStatus  = gcnew DataGridViewTextBoxColumn();  colStatus->HeaderText= "Status";  colStatus->Width= 90; colStatus->ReadOnly = true;
        colBaud    = gcnew DataGridViewTextBoxColumn();  colBaud->HeaderText  = "Baud";    colBaud->Width  = 70; colBaud->ReadOnly = true; colBaud->FillWeight = 8;
        colFirmware= gcnew DataGridViewTextBoxColumn();  colFirmware->HeaderText="Firmware";colFirmware->ReadOnly = true;
        colVendor  = gcnew DataGridViewTextBoxColumn();  colVendor->HeaderText = "Vendor"; colVendor->ReadOnly = true;
        colInputs  = gcnew DataGridViewTextBoxColumn();  colInputs->HeaderText = "Inputs"; colInputs->Width = 55; colInputs->ReadOnly = true; colInputs->FillWeight = 6;
        colOutputs = gcnew DataGridViewTextBoxColumn();  colOutputs->HeaderText= "Outputs";colOutputs->Width = 60; colOutputs->ReadOnly = true; colOutputs->FillWeight = 6;

        grid->Columns->Add(colCheck);
        grid->Columns->Add(colAddr);
        grid->Columns->Add(colStatus);
        grid->Columns->Add(colBaud);
        grid->Columns->Add(colFirmware);
        grid->Columns->Add(colVendor);
        grid->Columns->Add(colInputs);
        grid->Columns->Add(colOutputs);

        // Button panel below grid
        auto pnlBtn         = gcnew Panel();
        pnlBtn->Dock        = DockStyle::Bottom;
        pnlBtn->Height      = 38;
        pnlBtn->Padding     = System::Windows::Forms::Padding(4);

        btnConnectSel    = gcnew Button(); btnConnectSel->Text = "Connect Selected"; btnConnectSel->Location = Point(4, 6); btnConnectSel->Width = 130; btnConnectSel->BackColor = Color::ForestGreen; btnConnectSel->ForeColor = Color::White; btnConnectSel->FlatStyle = FlatStyle::Flat; btnConnectSel->Enabled = false;
        btnDisconnectAll = gcnew Button(); btnDisconnectAll->Text = "Disconnect All"; btnDisconnectAll->Location = Point(140, 6); btnDisconnectAll->Width = 110; btnDisconnectAll->Enabled = false;
        btnSelectAll     = gcnew Button(); btnSelectAll->Text = "Select All";     btnSelectAll->Location = Point(258, 6); btnSelectAll->Width = 80;
        btnDeselectAll   = gcnew Button(); btnDeselectAll->Text = "Deselect All";  btnDeselectAll->Location = Point(344, 6); btnDeselectAll->Width = 85;

        pnlBtn->Controls->Add(btnConnectSel);
        pnlBtn->Controls->Add(btnDisconnectAll);
        pnlBtn->Controls->Add(btnSelectAll);
        pnlBtn->Controls->Add(btnDeselectAll);

        grpDevices->Controls->Add(grid);
        grpDevices->Controls->Add(pnlBtn);

        // ── Log Group ─────────────────────────────────────────────────────────
        grpLog        = gcnew GroupBox();
        grpLog->Text  = "Event Log";
        grpLog->Dock  = DockStyle::Bottom;
        grpLog->Height= 160;

        rtbLog = gcnew RichTextBox();
        rtbLog->Dock      = DockStyle::Fill;
        rtbLog->ReadOnly  = true;
        rtbLog->BackColor = Color::FromArgb(20, 20, 20);
        rtbLog->ForeColor = Color::LimeGreen;
        rtbLog->Font      = gcnew Drawing::Font("Consolas", 8.5f);

        btnClearLog = gcnew Button(); btnClearLog->Text = "Clear"; btnClearLog->Dock = DockStyle::Bottom; btnClearLog->Height = 24;
        grpLog->Controls->Add(rtbLog);
        grpLog->Controls->Add(btnClearLog);

        // ── Status Strip ──────────────────────────────────────────────────────
        statusStrip = gcnew StatusStrip();
        lblStatus   = gcnew ToolStripStatusLabel("Ready");
        statusStrip->Items->Add(lblStatus);

        // ── UI Timer ──────────────────────────────────────────────────────────
        m_uiTimer = gcnew System::Windows::Forms::Timer(components);
        m_uiTimer->Interval = 500;

        // ── Layout ────────────────────────────────────────────────────────────
        auto pnlMain = gcnew Panel();
        pnlMain->Dock = DockStyle::Fill;
        pnlMain->Controls->Add(grpDevices);
        pnlMain->Controls->Add(grpLog);

        this->Controls->Add(pnlMain);
        this->Controls->Add(grpScan);
        this->Controls->Add(statusStrip);
    }

    // ── Events wiring ─────────────────────────────────────────────────────────
    void WireEvents() {
        btnRefreshPort->Click  += gcnew EventHandler(this, &MainForm::OnRefreshPort);
        btnScan->Click         += gcnew EventHandler(this, &MainForm::OnScan);
        btnStop->Click         += gcnew EventHandler(this, &MainForm::OnStop);
        btnConnectSel->Click   += gcnew EventHandler(this, &MainForm::OnConnectSelected);
        btnDisconnectAll->Click+= gcnew EventHandler(this, &MainForm::OnDisconnectAll);
        btnSelectAll->Click    += gcnew EventHandler(this, &MainForm::OnSelectAll);
        btnDeselectAll->Click  += gcnew EventHandler(this, &MainForm::OnDeselectAll);
        btnClearLog->Click     += gcnew EventHandler(this, &MainForm::OnClearLog);
        grid->CurrentCellDirtyStateChanged += gcnew EventHandler(this, &MainForm::OnGridDirtyStateChanged);
        grid->CellDoubleClick  += gcnew DataGridViewCellEventHandler(this, &MainForm::OnGridDoubleClick);
        m_uiTimer->Tick        += gcnew EventHandler(this, &MainForm::OnUiTimer);

        m_osdp->StatusChanged    += gcnew OsdpWrapper::StatusChangedDel(this, &MainForm::OnStatusChanged);
        m_osdp->OsdpEventArrived += gcnew OsdpWrapper::OsdpEventDel(this, &MainForm::OnOsdpEvent);
        m_osdp->ScanProgress     += gcnew OsdpWrapper::ScanProgressDel(this, &MainForm::OnScanProgress);
        m_osdp->ScanComplete     += gcnew OsdpWrapper::ScanCompleteDel(this, &MainForm::OnScanComplete);
        m_osdp->FwProgress       += gcnew OsdpWrapper::FwProgressDel(this, &MainForm::OnFwProgress);
    }

    // ── Helpers ───────────────────────────────────────────────────────────────
    void RefreshComPorts() {
        cmbPort->Items->Clear();
        for each (String^ p in m_osdp->ListPorts())
            cmbPort->Items->Add(p);
        if (cmbPort->Items->Count > 0) cmbPort->SelectedIndex = 0;
    }

    void AppendLog(String^ msg, Color color) {
        if (!this->IsHandleCreated || this->IsDisposed) return;
        if (rtbLog->InvokeRequired) {
            rtbLog->BeginInvoke(gcnew Action<String^, Color>(this, &MainForm::AppendLog), msg, color);
            return;
        }
        rtbLog->SelectionStart  = rtbLog->TextLength;
        rtbLog->SelectionLength = 0;
        rtbLog->SelectionColor  = color;
        rtbLog->AppendText(DateTime::Now.ToString("[HH:mm:ss] ") + msg + "\n");
        rtbLog->ScrollToCaret();
    }

    Color StatusColor(String^ s) {
        if (s == "Online")      return Color::LimeGreen;
        if (s == "Offline")     return Color::Red;
        if (s == "Connecting")  return Color::Yellow;
        if (s == "Loading...")  return Color::Orange;
        return Color::White;
    }

    void UpdateGridRow(int address, String^ status) {
        for each (DataGridViewRow^ row in grid->Rows) {
            if ((int)row->Cells[colAddr->Index]->Value == address) {
                row->Cells[colStatus->Index]->Value = status;
                row->Cells[colStatus->Index]->Style->ForeColor = StatusColor(status);

                auto dev = m_osdp->GetDevice(address);
                if (dev->IdentityLoaded) {
                    row->Cells[colFirmware->Index]->Value = dev->Firmware;
                    row->Cells[colVendor->Index]->Value   = dev->Vendor;
                }
                if (dev->CapsLoaded) {
                    row->Cells[colInputs->Index]->Value  = dev->NumInputs;
                    row->Cells[colOutputs->Index]->Value = dev->NumOutputs;
                }
                break;
            }
        }
    }

    // ── Button handlers ───────────────────────────────────────────────────────
    void OnRefreshPort(Object^ , EventArgs^ ) { RefreshComPorts(); }

    void OnScan(Object^ , EventArgs^ ) {
        if (cmbPort->SelectedItem == nullptr) {
            MessageBox::Show("Please select a COM port.", "OSDP Manager", MessageBoxButtons::OK, MessageBoxIcon::Warning);
            return;
        }

        String^ port = cmbPort->SelectedItem->ToString();
        int baud = Int32::Parse(cmbBaud->SelectedItem->ToString());

        if (!m_osdp->IsPortOpen()) {
            if (!m_osdp->OpenPort(port, baud)) {
                MessageBox::Show("Cannot open " + port, "OSDP Manager", MessageBoxButtons::OK, MessageBoxIcon::Error);
                return;
            }
        }

        int fromAddr = (int)numFrom->Value;
        int toAddr   = (int)numTo->Value;
        if (fromAddr > toAddr) {
            MessageBox::Show("Address From must be <= To.", "OSDP Manager", MessageBoxButtons::OK, MessageBoxIcon::Warning);
            return;
        }

        grid->Rows->Clear();
        m_scanFoundAddresses->Clear();
        pbScan->Minimum = fromAddr;
        pbScan->Maximum = toAddr;
        pbScan->Value   = fromAddr;
        btnScan->Enabled = false;
        btnStop->Enabled = true;
        btnConnectSel->Enabled = false;
        lblScanStatus->Text = "Scanning...";

        m_osdp->StartScan(fromAddr, toAddr);
    }

    void OnStop(Object^ , EventArgs^ ) { m_osdp->StopScan(); }

    void OnConnectSelected(Object^ , EventArgs^ ) {
        int baud = Int32::Parse(cmbBaud->SelectedItem->ToString());

        // Build the set of ticked addresses and their devices
        auto toConnect   = gcnew List<MDeviceInfo^>();
        auto tickedAddrs = gcnew System::Collections::Generic::HashSet<int>();
        for each (DataGridViewRow^ row in grid->Rows) {
            Object^ chkVal = row->Cells[colCheck->Index]->Value;
            if (chkVal == nullptr || !safe_cast<bool>(chkVal)) continue;
            int addr = (int)row->Cells[colAddr->Index]->Value;
            auto dev = gcnew MDeviceInfo();
            dev->Address  = addr;
            dev->BaudRate = baud;
            toConnect->Add(dev);
            tickedAddrs->Add(addr);
        }
        if (toConnect->Count == 0) {
            MessageBox::Show("Please tick at least one device.", "OSDP Manager", MessageBoxButtons::OK, MessageBoxIcon::Information);
            return;
        }

        // Enforce hardware limits: max 8 devices, addresses 0–7
        for each (MDeviceInfo^ d in toConnect) {
            if (d->Address < 0 || d->Address > 7) {
                MessageBox::Show("Address " + d->Address + " is out of range (0–7).",
                                 "OSDP Manager", MessageBoxButtons::OK, MessageBoxIcon::Warning);
                return;
            }
        }
        if (toConnect->Count > 8) {
            MessageBox::Show("Maximum 8 devices per port.\nCurrently selected: " + toConnect->Count,
                             "OSDP Manager", MessageBoxButtons::OK, MessageBoxIcon::Warning);
            return;
        }

        // Merge: keep any previously connected device not explicitly ticked
        // (re-connecting one device must not silently drop the others)
        if (m_connectedDevices != nullptr) {
            for each (MDeviceInfo^ prev in m_connectedDevices) {
                if (!tickedAddrs->Contains(prev->Address))
                    toConnect->Add(prev);
            }
        }

        if (m_osdp->ConnectDevices(toConnect)) {
            m_connectedDevices = toConnect;
            m_deviceOfflineTicks->Clear();
            btnDisconnectAll->Enabled = true;
            m_uiTimer->Start();
            AppendLog("Connecting " + toConnect->Count + " device(s)...", Color::Cyan);
        }
    }

    void OnDisconnectAll(Object^ , EventArgs^ ) {
        m_uiTimer->Stop();
        m_connectedDevices = nullptr;   // explicit user disconnect — disable auto-reconnect
        m_deviceOfflineTicks->Clear();
        m_osdp->DisconnectAll();
        btnDisconnectAll->Enabled = false;
        lblStatus->Text = "Disconnected";
        AppendLog("All devices disconnected.", Color::Orange);
        for each (DataGridViewRow^ row in grid->Rows)
            row->Cells[colStatus->Index]->Value = "Found";
    }

    void OnSelectAll(Object^ , EventArgs^ ) {
        for each (DataGridViewRow^ row in grid->Rows)
            row->Cells[colCheck->Index]->Value = true;
    }

    void OnDeselectAll(Object^ , EventArgs^ ) {
        for each (DataGridViewRow^ row in grid->Rows)
            row->Cells[colCheck->Index]->Value = false;
    }

    void OnClearLog(Object^ , EventArgs^ ) { rtbLog->Clear(); }

    void OnGridDirtyStateChanged(Object^ , EventArgs^ ) {
        if (grid->CurrentCell != nullptr &&
            grid->CurrentCell->ColumnIndex == colCheck->Index &&
            grid->IsCurrentCellDirty)
            grid->CommitEdit(DataGridViewDataErrorContexts::Commit);
    }

    void OnGridDoubleClick(Object^ , DataGridViewCellEventArgs^ e) {
        if (e->RowIndex < 0) return;
        auto row = grid->Rows[e->RowIndex];
        int addr = (int)row->Cells[colAddr->Index]->Value;
        auto status = (String^)row->Cells[colStatus->Index]->Value;
        if (status != "Online" && status != "Loading...") return;
        auto dev = m_osdp->GetDevice(addr);
        auto frm = gcnew DeviceForm(m_osdp, dev);
        frm->Show(this);
    }

    // ── OSDP callbacks (may fire on native thread) ────────────────────────────
    void OnStatusChanged(int address, String^ status) {
        if (!this->IsHandleCreated || this->IsDisposed) return;
        if (this->InvokeRequired) {
            this->BeginInvoke(gcnew OsdpWrapper::StatusChangedDel(this, &MainForm::OnStatusChanged), address, status);
            return;
        }
        UpdateGridRow(address, status);
        int online = 0;
        for each (DataGridViewRow^ r in grid->Rows)
            if ((String^)r->Cells[colStatus->Index]->Value == "Online") online++;
        lblStatus->Text = String::Format("Online: {0} / {1}", online, grid->Rows->Count);
        AppendLog(String::Format("Address {0}: {1}", address, status), StatusColor(status));
    }

    void OnOsdpEvent(MEvent^ ev) {
        if (!this->IsHandleCreated || this->IsDisposed) return;
        if (this->InvokeRequired) {
            this->BeginInvoke(gcnew OsdpWrapper::OsdpEventDel(this, &MainForm::OnOsdpEvent), ev);
            return;
        }
        String^ msg = String::Format("[{0}] Addr {1} | {2}: {3}", ev->Timestamp, ev->Address, ev->Type, ev->Data);
        AppendLog(msg, Color::LightYellow);
    }

    void OnScanProgress(int current, int from, int to, List<int>^ found) {
        if (!this->IsHandleCreated || this->IsDisposed) return;
        if (this->InvokeRequired) {
            this->BeginInvoke(gcnew OsdpWrapper::ScanProgressDel(this, &MainForm::OnScanProgress), current, from, to, found);
            return;
        }
        pbScan->Value = Math::Max(Math::Min(current, to), from);
        lblScanStatus->Text = String::Format("Scanning address {0} / {1}  (Found: {2})", current, to, found->Count);

        // Add newly discovered devices to grid
        for each (int addr in found) {
            if (!m_scanFoundAddresses->Contains(addr)) {
                m_scanFoundAddresses->Add(addr);
                int row = grid->Rows->Add();
                grid->Rows[row]->Cells[colCheck->Index]->Value   = false;
                grid->Rows[row]->Cells[colAddr->Index]->Value    = addr;
                grid->Rows[row]->Cells[colStatus->Index]->Value  = "Found";
                grid->Rows[row]->Cells[colBaud->Index]->Value    = cmbBaud->SelectedItem->ToString();
                grid->Rows[row]->Cells[colFirmware->Index]->Value= "";
                grid->Rows[row]->Cells[colVendor->Index]->Value  = "";
                grid->Rows[row]->Cells[colInputs->Index]->Value  = "";
                grid->Rows[row]->Cells[colOutputs->Index]->Value = "";
                AppendLog("Found device at address " + addr, Color::Cyan);
            }
        }
    }

    void OnScanComplete() {
        if (!this->IsHandleCreated || this->IsDisposed) return;
        if (this->InvokeRequired) {
            this->BeginInvoke(gcnew OsdpWrapper::ScanCompleteDel(this, &MainForm::OnScanComplete));
            return;
        }
        btnScan->Enabled  = true;
        btnStop->Enabled  = false;
        btnConnectSel->Enabled = (grid->Rows->Count > 0);
        pbScan->Value     = pbScan->Maximum;
        lblScanStatus->Text = String::Format("Scan complete. Found {0} device(s).", m_scanFoundAddresses->Count);
        AppendLog("Scan complete. Found " + m_scanFoundAddresses->Count + " device(s).", Color::LimeGreen);
    }

    void OnFwProgress(int address, int pct, String^ status) {
        if (!this->IsHandleCreated || this->IsDisposed) return;
        if (this->InvokeRequired) {
            this->BeginInvoke(gcnew OsdpWrapper::FwProgressDel(this, &MainForm::OnFwProgress), address, pct, status);
            return;
        }
        AppendLog(String::Format("FW Update Addr {0}: {1}% - {2}", address, pct, status), Color::Yellow);
    }

    void OnUiTimer(Object^ , EventArgs^ ) {
        for each (DataGridViewRow^ row in grid->Rows) {
            if (row->Cells[colAddr->Index]->Value == nullptr) continue;
            int addr = (int)row->Cells[colAddr->Index]->Value;
            auto dev = m_osdp->GetDevice(addr);
            if (dev->Address != addr) continue;
            row->Cells[colStatus->Index]->Value = dev->Status;
            row->Cells[colStatus->Index]->Style->ForeColor = StatusColor(dev->Status);
            if (dev->CapsLoaded) {
                row->Cells[colInputs->Index]->Value  = dev->NumInputs;
                row->Cells[colOutputs->Index]->Value = dev->NumOutputs;
            }
            if (dev->IdentityLoaded) {
                row->Cells[colFirmware->Index]->Value = dev->Firmware;
                row->Cells[colVendor->Index]->Value   = dev->Vendor;
            }
        }

        // ── Per-device auto-reconnect ──────────────────────────────────────────
        // Track each connected device independently. If any device is offline
        // for ≥15 s (30 ticks × 500 ms), force a full reconnect.
        // Countdown shown in lblScanStatus (not lblStatus, which is overwritten
        // by OnStatusChanged on every status event).
        if (m_connectedDevices != nullptr && m_connectedDevices->Count > 0) {
            int  maxTicks   = 0;
            bool needRecon  = false;
            auto offlineParts = gcnew System::Text::StringBuilder();

            for each (MDeviceInfo^ cd in m_connectedDevices) {
                auto d = m_osdp->GetDevice(cd->Address);
                bool alive = (d->Address == cd->Address &&
                              (d->Status == "Online" ||
                               d->Status == "Connecting" ||
                               d->Status == "Loading..."));
                int ticks = 0;
                m_deviceOfflineTicks->TryGetValue(cd->Address, ticks);

                if (alive) {
                    ticks = 0;
                } else {
                    ticks++;
                    int secs = ticks / 2;
                    offlineParts->AppendFormat("Addr {0}: {1}s  ", cd->Address, secs);
                    if (ticks >= 30) needRecon = true;
                }
                m_deviceOfflineTicks[cd->Address] = ticks;
                if (ticks > maxTicks) maxTicks = ticks;
            }

            if (maxTicks > 0) {
                int secsLeft = (30 - maxTicks) / 2;
                String^ countdown = secsLeft > 0
                    ? String::Format("(reconnect in {0}s)", secsLeft)
                    : "(reconnecting...)";
                lblScanStatus->Text = offlineParts->ToString() + countdown;
            } else {
                lblScanStatus->Text = "";
            }

            if (needRecon) {
                m_deviceOfflineTicks->Clear();
                AppendLog("Auto-reconnecting " + m_connectedDevices->Count + " device(s)...", Color::Yellow);
                if (!m_osdp->IsPortOpen() && cmbPort->SelectedItem != nullptr)
                    m_osdp->OpenPort(cmbPort->SelectedItem->ToString(),
                                     Int32::Parse(cmbBaud->SelectedItem->ToString()));
                m_osdp->ConnectDevices(m_connectedDevices);
            }
        }
    }
};

} // namespace OsdpUI
