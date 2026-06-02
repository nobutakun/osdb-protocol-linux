#pragma once
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include "OsdpWrapper.h"

namespace OsdpUI {

using namespace System;
using namespace System::Windows::Forms;
using namespace System::Drawing;
using namespace System::Collections::Generic;

public ref class DeviceForm : public Form {
public:
    DeviceForm(OsdpWrapper^ osdp, MDeviceInfo^ dev) {
        m_osdp = osdp;
        m_dev  = dev;
        InitializeComponent();
        PopulateInfo();
        BuildIOPanel();
        WireEvents();

        // Subscribe to live updates
        m_osdp->StatusChanged    += gcnew OsdpWrapper::StatusChangedDel(this, &DeviceForm::OnStatusChanged);
        m_osdp->OsdpEventArrived += gcnew OsdpWrapper::OsdpEventDel(this, &DeviceForm::OnOsdpEvent);
        m_osdp->FwProgress       += gcnew OsdpWrapper::FwProgressDel(this, &DeviceForm::OnFwProgress);

        m_uiTimer->Start();
    }

    ~DeviceForm() {
        m_uiTimer->Stop();
        m_osdp->StatusChanged    -= gcnew OsdpWrapper::StatusChangedDel(this, &DeviceForm::OnStatusChanged);
        m_osdp->OsdpEventArrived -= gcnew OsdpWrapper::OsdpEventDel(this, &DeviceForm::OnOsdpEvent);
        m_osdp->FwProgress       -= gcnew OsdpWrapper::FwProgressDel(this, &DeviceForm::OnFwProgress);
        if (components) delete components;
    }

private:
    OsdpWrapper^  m_osdp;
    MDeviceInfo^  m_dev;
    System::ComponentModel::Container^ components;

    // ── Top header ─────────────────────────────────────────────────────────────
    Panel^  pnlHeader;
    Label^  lblTitle;
    Label^  lblStatusBadge;

    // ── Tab control ────────────────────────────────────────────────────────────
    TabControl^ tabs;

    // Tab: Device Info
    TabPage^    tabInfo;
    ListView^   lvInfo;

    // Tab: I/O Control
    TabPage^    tabIO;
    GroupBox^   grpOutputs;
    GroupBox^   grpInputs;
    GroupBox^   grpLed;
    GroupBox^   grpBuzzer;
    List<Button^>^   outputButtons;
    NumericUpDown^ numOutputTimer;
    List<Panel^>^    inputIndicators;

    // LED controls
    NumericUpDown^ numLedIndex;
    CheckBox^      chkLedBlink;
    Button^        btnLedRed;
    Button^        btnLedGreen;
    Button^        btnLedBlue;
    Button^        btnLedOff;

    // Buzzer controls
    NumericUpDown^ numBuzzTone;
    NumericUpDown^ numBuzzOnMs;
    NumericUpDown^ numBuzzOffMs;
    NumericUpDown^ numBuzzCount;
    Button^        btnBuzz;

    // Tab: Events
    TabPage^       tabEvents;
    ListView^      lvEvents;
    Button^        btnClearEvents;
    Button^        btnRestart;

    // Tab: Firmware Update
    TabPage^         tabFw;
    Label^           lblCurrentFw;
    TextBox^         txtFwFile;
    Button^          btnBrowseFw;
    Button^          btnStartFw;
    ProgressBar^     pbFw;
    Label^           lblFwStatus;
    RichTextBox^     rtbFwLog;

    // Timer for I/O state refresh
    System::Windows::Forms::Timer^ m_uiTimer;

    // ── Static helpers (lambdas forbidden in managed methods under /clr) ───────
    static void AddInfoRow(ListView^ lv, String^ k, String^ v) {
        auto item = gcnew ListViewItem(k);
        item->SubItems->Add(v);
        lv->Items->Add(item);
    }

    static void AddGroupLabel(GroupBox^ g, String^ t, int x) {
        auto l = gcnew Label(); l->Text = t; l->Location = Point(x, 22); l->AutoSize = true;
        g->Controls->Add(l);
    }

    static void AddTabControl(TabPage^ t, Control^ c) {
        t->Controls->Add(c);
    }

    // ── InitializeComponent ────────────────────────────────────────────────────
    void InitializeComponent() {
        components = gcnew System::ComponentModel::Container();
        this->Text          = "Device: Address " + m_dev->Address;
        this->Size          = System::Drawing::Size(760, 620);
        this->StartPosition = FormStartPosition::CenterParent;
        this->Font          = gcnew Drawing::Font("Segoe UI", 9.0f);

        // Header
        pnlHeader            = gcnew Panel();
        pnlHeader->Dock      = DockStyle::Top;
        pnlHeader->Height    = 44;
        pnlHeader->BackColor = Color::FromArgb(40, 40, 60);

        lblTitle = gcnew Label();
        lblTitle->Text      = String::Format("OSDP Device  |  Address: {0}  |  Baud: {1}", m_dev->Address, m_dev->BaudRate);
        lblTitle->ForeColor = Color::White;
        lblTitle->Font      = gcnew Drawing::Font("Segoe UI", 11.0f, FontStyle::Bold);
        lblTitle->Location  = Point(10, 10);
        lblTitle->AutoSize  = true;

        lblStatusBadge = gcnew Label();
        lblStatusBadge->Text      = m_dev->Status;
        lblStatusBadge->ForeColor = StatusColor(m_dev->Status);
        lblStatusBadge->Font      = gcnew Drawing::Font("Segoe UI", 10.0f, FontStyle::Bold);
        lblStatusBadge->Location  = Point(580, 12);
        lblStatusBadge->AutoSize  = true;

        pnlHeader->Controls->Add(lblTitle);
        pnlHeader->Controls->Add(lblStatusBadge);

        // Tabs
        tabs = gcnew TabControl();
        tabs->Dock = DockStyle::Fill;

        tabInfo   = gcnew TabPage("Device Info");
        tabIO     = gcnew TabPage("I/O Control");
        tabEvents = gcnew TabPage("Events");
        tabFw     = gcnew TabPage("Firmware Update");

        tabs->TabPages->Add(tabInfo);
        tabs->TabPages->Add(tabIO);
        tabs->TabPages->Add(tabEvents);
        tabs->TabPages->Add(tabFw);

        BuildInfoTab();
        BuildEventsTab();
        BuildFwTab();

        m_uiTimer = gcnew System::Windows::Forms::Timer(components);
        m_uiTimer->Interval = 500;

        this->Controls->Add(tabs);
        this->Controls->Add(pnlHeader);
    }

    // ── Tab: Device Info ───────────────────────────────────────────────────────
    void BuildInfoTab() {
        lvInfo = gcnew ListView();
        lvInfo->Dock     = DockStyle::Fill;
        lvInfo->View     = View::Details;
        lvInfo->FullRowSelect = true;
        lvInfo->GridLines = true;
        lvInfo->Columns->Add("Property", 200);
        lvInfo->Columns->Add("Value",    400);
        tabInfo->Controls->Add(lvInfo);
    }

    void PopulateInfo() {
        lvInfo->Items->Clear();
        AddInfoRow(lvInfo, "Address",          m_dev->Address.ToString());
        AddInfoRow(lvInfo, "Baud Rate",        m_dev->BaudRate.ToString());
        AddInfoRow(lvInfo, "Status",           m_dev->Status);
        AddInfoRow(lvInfo, "Firmware Version", m_dev->IdentityLoaded ? m_dev->Firmware      : "(loading...)");
        AddInfoRow(lvInfo, "Vendor",           m_dev->IdentityLoaded ? m_dev->Vendor        : "(loading...)");
        AddInfoRow(lvInfo, "Serial Number",    m_dev->IdentityLoaded ? m_dev->SerialNumber  : "(loading...)");
        AddInfoRow(lvInfo, "Num Inputs",       m_dev->CapsLoaded ? m_dev->NumInputs.ToString()  : "(loading...)");
        AddInfoRow(lvInfo, "Num Outputs",      m_dev->CapsLoaded ? m_dev->NumOutputs.ToString() : "(loading...)");
        AddInfoRow(lvInfo, "Num LEDs",         m_dev->CapsLoaded ? m_dev->NumLeds.ToString()    : "(loading...)");
        AddInfoRow(lvInfo, "Secure Channel",   "(from SC status mask)");
    }

    // ── Tab: I/O Control ──────────────────────────────────────────────────────
    void BuildIOPanel() {
        outputButtons    = gcnew List<Button^>();
        inputIndicators  = gcnew List<Panel^>();

        // ── Outputs ───────────────────────────────────────────────────────────
        grpOutputs        = gcnew GroupBox();
        grpOutputs->Text  = "Outputs (Relay / Digital Out)";
        grpOutputs->Dock  = DockStyle::Top;
        grpOutputs->Height= 100;
        grpOutputs->AutoSize = true;


            //them mơi
        auto lblTimer = gcnew Label();
        lblTimer->Text     = "Timer (1=100ms, 0=permanent):";
        lblTimer->Location = Point(8, 78);
        lblTimer->AutoSize = true;
        grpOutputs->Controls->Add(lblTimer);

        numOutputTimer = gcnew NumericUpDown();
        numOutputTimer->Location = Point(210, 75);
        numOutputTimer->Width    = 70;
        numOutputTimer->Minimum  = 0;
        numOutputTimer->Maximum  = 9999;
        numOutputTimer->Value    = 0;
        grpOutputs->Controls->Add(numOutputTimer);
        //them mơi



        int numOut = m_dev->NumOutputs > 0 ? m_dev->NumOutputs : 8;
        for (int i = 0; i < numOut; ++i) {
            auto btn        = gcnew Button();
            btn->Text       = "OUT-" + i + "\nOFF";
            btn->Size       = System::Drawing::Size(70, 52);
            btn->Location   = Point(8 + i * 76, 18);
            btn->Tag        = i;
            btn->BackColor  = Color::DimGray;
            btn->ForeColor  = Color::White;
            btn->FlatStyle  = FlatStyle::Flat;
            btn->Font       = gcnew Drawing::Font("Segoe UI", 8.5f, FontStyle::Bold);
            btn->Click     += gcnew EventHandler(this, &DeviceForm::OnOutputClick);
            grpOutputs->Controls->Add(btn);
            outputButtons->Add(btn);
        }

        // ── Inputs ────────────────────────────────────────────────────────────
        grpInputs        = gcnew GroupBox();
        grpInputs->Text  = "Inputs (Digital In / Contact)";
        grpInputs->Dock  = DockStyle::Top;
        grpInputs->Height= 100;
        grpInputs->AutoSize = true;

        int numIn = m_dev->NumInputs > 0 ? m_dev->NumInputs : 8;
        for (int i = 0; i < numIn; ++i) {
            auto pnl        = gcnew Panel();
            pnl->Size       = System::Drawing::Size(54, 40);
            pnl->Location   = Point(8 + i * 60, 20);
            pnl->BackColor  = Color::DimGray;
            pnl->BorderStyle= BorderStyle::FixedSingle;

            auto lbl        = gcnew Label();
            lbl->Text       = "IN-" + i;
            lbl->Dock       = DockStyle::Fill;
            lbl->TextAlign  = ContentAlignment::MiddleCenter;
            lbl->ForeColor  = Color::White;
            lbl->Font       = gcnew Drawing::Font("Segoe UI", 7.5f);
            pnl->Controls->Add(lbl);
            grpInputs->Controls->Add(pnl);
            inputIndicators->Add(pnl);
        }

        // ── LED Control ────────────────────────────────────────────────────────
        grpLed        = gcnew GroupBox();
        grpLed->Text  = "LED Control";
        grpLed->Dock  = DockStyle::Top;
        grpLed->Height= 70;

        AddGroupLabel(grpLed, "LED#:", 8);
        numLedIndex = gcnew NumericUpDown(); numLedIndex->Location = Point(45, 18); numLedIndex->Width = 45; numLedIndex->Minimum = 0; numLedIndex->Maximum = 15;
        chkLedBlink = gcnew CheckBox(); chkLedBlink->Text = "Blink"; chkLedBlink->Location = Point(100, 18);

        btnLedRed   = MakeColorBtn("Red",   Color::Red,   Point(160, 16));
        btnLedGreen = MakeColorBtn("Green", Color::Green, Point(220, 16));
        btnLedBlue  = MakeColorBtn("Blue",  Color::Blue,  Point(280, 16));
        btnLedOff   = MakeColorBtn("Off",   Color::Gray,  Point(340, 16));

        grpLed->Controls->Add(numLedIndex);
        grpLed->Controls->Add(chkLedBlink);
        grpLed->Controls->Add(btnLedRed);
        grpLed->Controls->Add(btnLedGreen);
        grpLed->Controls->Add(btnLedBlue);
        grpLed->Controls->Add(btnLedOff);

        // ── Buzzer Control ─────────────────────────────────────────────────────
        grpBuzzer        = gcnew GroupBox();
        grpBuzzer->Text  = "Buzzer Control";
        grpBuzzer->Dock  = DockStyle::Top;
        grpBuzzer->Height= 70;

        AddGroupLabel(grpBuzzer, "Tone:", 8);
        numBuzzTone  = MakeNumeric(grpBuzzer, 48, 18, 0, 3, 1);
        AddGroupLabel(grpBuzzer, "On(ms):", 95);
        numBuzzOnMs  = MakeNumeric(grpBuzzer, 145, 18, 0, 9999, 500);
        AddGroupLabel(grpBuzzer, "Off(ms):", 205);
        numBuzzOffMs = MakeNumeric(grpBuzzer, 258, 18, 0, 9999, 500);
        AddGroupLabel(grpBuzzer, "Count:", 320);
        numBuzzCount = MakeNumeric(grpBuzzer, 362, 18, 0, 255, 3);
        btnBuzz = gcnew Button(); btnBuzz->Text = "Buzz!"; btnBuzz->Location = Point(430, 16); btnBuzz->Width = 60;
        btnBuzz->Click += gcnew EventHandler(this, &DeviceForm::OnBuzz);
        grpBuzzer->Controls->Add(btnBuzz);

        auto pnlIO = gcnew Panel();
        pnlIO->Dock = DockStyle::Fill;
        pnlIO->AutoScroll = true;
        pnlIO->Controls->Add(grpBuzzer);
        pnlIO->Controls->Add(grpLed);
        pnlIO->Controls->Add(grpInputs);
        pnlIO->Controls->Add(grpOutputs);

        tabIO->Controls->Add(pnlIO);
    }

    Button^ MakeColorBtn(String^ text, Color color, Point loc) {
        auto b = gcnew Button(); b->Text = text; b->Location = loc; b->Width = 55; b->Height = 26;
        b->BackColor = color; b->ForeColor = Color::White; b->FlatStyle = FlatStyle::Flat; b->Tag = color;
        b->Click += gcnew EventHandler(this, &DeviceForm::OnLedColor);
        return b;
    }

    NumericUpDown^ MakeNumeric(Control^ parent, int x, int y, int min, int max, int val) {
        auto n = gcnew NumericUpDown(); n->Location = Point(x, y); n->Width = 65;
        n->Minimum = min; n->Maximum = max; n->Value = val;
        parent->Controls->Add(n); return n;
    }

    // ── Tab: Events ────────────────────────────────────────────────────────────
    void BuildEventsTab() {
        // Toolbar
        auto pnlTop = gcnew Panel();
        pnlTop->Dock   = DockStyle::Top;
        pnlTop->Height = 34;

        btnClearEvents = gcnew Button();
        btnClearEvents->Text     = "Clear";
        btnClearEvents->Location = Point(6, 5);
        btnClearEvents->Width    = 60;
        btnClearEvents->Click   += gcnew EventHandler(this, &DeviceForm::OnClearEvents);
        pnlTop->Controls->Add(btnClearEvents);

        btnRestart = gcnew Button();
        btnRestart->Text      = "Restart Device";
        btnRestart->Location  = Point(72, 5);
        btnRestart->Width     = 105;
        btnRestart->BackColor = Color::DarkSlateBlue;
        btnRestart->ForeColor = Color::White;
        btnRestart->FlatStyle = FlatStyle::Flat;
        btnRestart->Click    += gcnew EventHandler(this, &DeviceForm::OnRestartDevice);
        pnlTop->Controls->Add(btnRestart);

        auto lblHint = gcnew Label();
        lblHint->Text      = "red=IN active  blue=IN inactive  purple=OUT  green=card  teal=connect  yellow=firmware";
        lblHint->Location  = Point(184, 10);
        lblHint->AutoSize  = true;
        lblHint->ForeColor = Color::DimGray;
        pnlTop->Controls->Add(lblHint);

        lvEvents = gcnew ListView();
        lvEvents->Dock        = DockStyle::Fill;
        lvEvents->View        = View::Details;
        lvEvents->FullRowSelect = true;
        lvEvents->GridLines   = true;
        lvEvents->OwnerDraw   = false;
        lvEvents->Columns->Add("Timestamp", 130);
        lvEvents->Columns->Add("Type",       90);
        lvEvents->Columns->Add("Data",      420);

        tabEvents->Controls->Add(lvEvents);
        tabEvents->Controls->Add(pnlTop);
    }

    // ── Tab: Firmware Update ───────────────────────────────────────────────────
    void BuildFwTab() {
        int y = 20;

        lblCurrentFw = gcnew Label();
        lblCurrentFw->Text = "Current Firmware: " + (m_dev->IdentityLoaded ? m_dev->Firmware : "(loading...)");
        lblCurrentFw->Location = Point(12, y); lblCurrentFw->AutoSize = true; AddTabControl(tabFw, lblCurrentFw); y += 30;

        auto lblFile = gcnew Label(); lblFile->Text = "Firmware File:"; lblFile->Location = Point(12, y); lblFile->AutoSize = true; AddTabControl(tabFw, lblFile);
        txtFwFile = gcnew TextBox(); txtFwFile->Location = Point(110, y - 3); txtFwFile->Width = 460; AddTabControl(tabFw, txtFwFile);
        btnBrowseFw = gcnew Button(); btnBrowseFw->Text = "Browse..."; btnBrowseFw->Location = Point(578, y - 4); btnBrowseFw->Width = 80; AddTabControl(tabFw, btnBrowseFw);
        y += 34;

        btnStartFw = gcnew Button(); btnStartFw->Text = "Start Firmware Update"; btnStartFw->Location = Point(12, y); btnStartFw->Width = 160;
        btnStartFw->BackColor = Color::DarkOrange; btnStartFw->ForeColor = Color::White; btnStartFw->FlatStyle = FlatStyle::Flat;
        AddTabControl(tabFw, btnStartFw); y += 36;

        pbFw = gcnew ProgressBar(); pbFw->Location = Point(12, y); pbFw->Width = 640; pbFw->Height = 20; AddTabControl(tabFw, pbFw); y += 28;

        lblFwStatus = gcnew Label(); lblFwStatus->Text = "Ready"; lblFwStatus->Location = Point(12, y); lblFwStatus->AutoSize = true; AddTabControl(tabFw, lblFwStatus); y += 26;

        auto lblLog = gcnew Label(); lblLog->Text = "Update Log:"; lblLog->Location = Point(12, y); lblLog->AutoSize = true; AddTabControl(tabFw, lblLog); y += 20;
        rtbFwLog = gcnew RichTextBox(); rtbFwLog->Location = Point(12, y); rtbFwLog->Size = System::Drawing::Size(640, 180);
        rtbFwLog->ReadOnly = true; rtbFwLog->BackColor = Color::FromArgb(20,20,20); rtbFwLog->ForeColor = Color::LightGray;
        rtbFwLog->Font = gcnew Drawing::Font("Consolas", 8.5f); AddTabControl(tabFw, rtbFwLog);
    }

    // ── Events wiring ─────────────────────────────────────────────────────────
    void WireEvents() {
        btnBrowseFw->Click += gcnew EventHandler(this, &DeviceForm::OnBrowseFw);
        btnStartFw->Click  += gcnew EventHandler(this, &DeviceForm::OnStartFw);
        btnLedRed->Click   += gcnew EventHandler(this, &DeviceForm::OnLedColor);
        btnLedGreen->Click += gcnew EventHandler(this, &DeviceForm::OnLedColor);
        btnLedBlue->Click  += gcnew EventHandler(this, &DeviceForm::OnLedColor);
        btnLedOff->Click   += gcnew EventHandler(this, &DeviceForm::OnLedColor);
        m_uiTimer->Tick    += gcnew EventHandler(this, &DeviceForm::OnTimer);
    }

    // ── Helpers ───────────────────────────────────────────────────────────────
    Color StatusColor(String^ s) {
        if (s == "Online")     return Color::LimeGreen;
        if (s == "Offline")    return Color::Red;
        if (s == "Connecting") return Color::Yellow;
        return Color::Orange;
    }

    void RefreshIOState() {
        auto dev = m_osdp->GetDevice(m_dev->Address);
        if (!dev->CapsLoaded) return;

        for (int i = 0; i < outputButtons->Count && i < dev->OutputState->Count; ++i) {
            bool on = dev->OutputState[i];
            outputButtons[i]->BackColor = on ? Color::ForestGreen : Color::DimGray;
            outputButtons[i]->Text      = "OUT-" + i + "\n" + (on ? "ON" : "OFF");
        }
        for (int i = 0; i < inputIndicators->Count && i < dev->InputState->Count; ++i) {
            bool active = dev->InputState[i];
            inputIndicators[i]->BackColor = active ? Color::Crimson : Color::DimGray;
        }
    }

    // ── Button handlers ───────────────────────────────────────────────────────
    void OnOutputClick(Object^ sender, EventArgs^ ) {
        auto btn = safe_cast<Button^>(sender);
        int  idx = (int)btn->Tag;
        auto dev = m_osdp->GetDevice(m_dev->Address);
        // Prefer device state; fall back to button visual when outputState not yet populated
        bool cur = (idx < dev->OutputState->Count)
                   ? dev->OutputState[idx]
                   : (btn->BackColor == Color::ForestGreen);
        bool next = !cur;
        uint16_t tc = (uint16_t)numOutputTimer->Value;
        if (m_osdp->SendOutput(m_dev->Address, idx, next, tc)) {
            btn->BackColor = next ? Color::ForestGreen : Color::DimGray;
            btn->Text      = "OUT-" + idx + "\n" + (next ? "ON" : "OFF");
        }
    }

    void OnLedColor(Object^ sender, EventArgs^ ) {
        auto btn = safe_cast<Button^>(sender);
        int  led = (int)numLedIndex->Value;
        bool blink = chkLedBlink->Checked;
        Color c = (Color)btn->Tag;
        m_osdp->SendLed(m_dev->Address, led,
            c.R, c.G, c.B, blink);
    }

    void OnBuzz(Object^ , EventArgs^ ) {
        m_osdp->SendBuzzer(m_dev->Address,
            (uint8_t)numBuzzTone->Value,
            (uint16_t)numBuzzOnMs->Value,
            (uint16_t)numBuzzOffMs->Value,
            (uint8_t)numBuzzCount->Value);
    }

    void OnBrowseFw(Object^ , EventArgs^ ) {
        auto dlg = gcnew OpenFileDialog();
        dlg->Title  = "Select Firmware File";
        dlg->Filter = "Firmware files (*.bin;*.fw)|*.bin;*.fw|All files (*.*)|*.*";
        // Use fully-qualified enum to avoid collision with Windows OK/Yes macros
        if (dlg->ShowDialog() == System::Windows::Forms::DialogResult::OK)
            txtFwFile->Text = dlg->FileName;
    }

    void OnStartFw(Object^ , EventArgs^ ) {
        if (String::IsNullOrWhiteSpace(txtFwFile->Text)) {
            MessageBox::Show("Please select a firmware file.", "OSDP Manager", MessageBoxButtons::OK, MessageBoxIcon::Warning);
            return;
        }
        if (MessageBox::Show(
                "Start firmware update for address " + m_dev->Address + "?\nDo not disconnect during update.",
                "Confirm Firmware Update", MessageBoxButtons::YesNo, MessageBoxIcon::Warning)
            != System::Windows::Forms::DialogResult::Yes) return;

        pbFw->Value = 0;
        lblFwStatus->Text = "Starting...";
        btnStartFw->Enabled = false;
        rtbFwLog->Clear();

        if (!m_osdp->StartFirmwareUpdate(m_dev->Address, txtFwFile->Text)) {
            lblFwStatus->Text = "Failed to start update.";
            btnStartFw->Enabled = true;
        }
    }

    // ── OSDP callbacks ────────────────────────────────────────────────────────
    void OnStatusChanged(int address, String^ status) {
        if (address != m_dev->Address) return;
        if (this->InvokeRequired) {
            this->BeginInvoke(gcnew OsdpWrapper::StatusChangedDel(this, &DeviceForm::OnStatusChanged), address, status);
            return;
        }
        lblStatusBadge->Text      = status;
        lblStatusBadge->ForeColor = StatusColor(status);
        if (status == "Online") {
            auto dev = m_osdp->GetDevice(address);
            m_dev = dev;
            PopulateInfo();
            lblCurrentFw->Text = "Current Firmware: " + dev->Firmware;
        }
    }

    void OnOsdpEvent(MEvent^ ev) {
        if (ev->Address != m_dev->Address) return;
        if (this->InvokeRequired) {
            this->BeginInvoke(gcnew OsdpWrapper::OsdpEventDel(this, &DeviceForm::OnOsdpEvent), ev);
            return;
        }
        auto item = gcnew ListViewItem(ev->Timestamp);
        item->SubItems->Add(ev->Type);
        item->SubItems->Add(ev->Data);

        // Color-code by event type
        if (ev->Type == "Input") {
            bool active = ev->Data->Contains("ACTIVE") && !ev->Data->Contains("INACTIVE");
            item->BackColor = active ? Color::FromArgb(255, 200, 200)   // red — input active
                                     : Color::FromArgb(210, 220, 255);  // blue — input inactive
        } else if (ev->Type == "Output") {
            bool on = ev->Data->Contains(": ON");
            item->BackColor = on ? Color::FromArgb(230, 200, 255)       // purple — output ON
                                 : Color::FromArgb(220, 210, 235);      // light purple — output OFF
        } else if (ev->Type == "Connected") {
            item->BackColor = Color::FromArgb(180, 255, 210);           // teal-green — connected
        } else if (ev->Type == "Disconnected") {
            item->BackColor = Color::FromArgb(255, 190, 190);           // red — disconnected
        } else if (ev->Type == "Firmware") {
            item->BackColor = Color::FromArgb(255, 250, 180);           // yellow — firmware event
        } else if (ev->Type == "CardRead") {
            item->BackColor = Color::FromArgb(200, 240, 210);           // green — card read
        } else if (ev->Type == "Keypress") {
            item->BackColor = Color::FromArgb(255, 235, 180);           // orange — keypress
        }

        lvEvents->Items->Insert(0, item);
        if (lvEvents->Items->Count > 500) lvEvents->Items->RemoveAt(500);
    }

    void OnClearEvents(Object^ , EventArgs^ ) {
        lvEvents->Items->Clear();
    }

    void OnRestartDevice(Object^ , EventArgs^ ) {
        if (MessageBox::Show(
                "Send soft reset command to device at address " + m_dev->Address + "?",
                "Restart Device", MessageBoxButtons::YesNo, MessageBoxIcon::Warning)
            != System::Windows::Forms::DialogResult::Yes) return;
        if (!m_osdp->SendRestart(m_dev->Address))
            MessageBox::Show("Failed to queue restart command.", "Restart Device",
                             MessageBoxButtons::OK, MessageBoxIcon::Error);
    }

    void OnFwProgress(int address, int pct, String^ status) {
        if (address != m_dev->Address) return;
        if (this->InvokeRequired) {
            this->BeginInvoke(gcnew OsdpWrapper::FwProgressDel(this, &DeviceForm::OnFwProgress), address, pct, status);
            return;
        }
        // pct == -1 means transfer failed — don't update the progress bar value
        if (pct >= 0) pbFw->Value = Math::Min(pct, 100);
        lblFwStatus->Text = (pct >= 0)
            ? status + " (" + pct + "%)"
            : status;
        rtbFwLog->AppendText(DateTime::Now.ToString("[HH:mm:ss] ") + status +
                             (pct >= 0 ? " " + pct + "%" : "") + "\n");
        rtbFwLog->ScrollToCaret();
        if (status == "Done" || status == "Failed")
            btnStartFw->Enabled = true;
    }

    void OnTimer(Object^ , EventArgs^ ) { RefreshIOState(); }
};

} // namespace OsdpUI
