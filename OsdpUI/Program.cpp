#include "MainForm.h"
#include "../OsdpCore/FileLogger.h"
#include <windows.h>

using namespace System;
using namespace System::Windows::Forms;
using namespace System::Threading;

static void OnThreadException(Object^, ThreadExceptionEventArgs^ e) {
    std::string msg = msclr::interop::marshal_as<std::string>(e->Exception->ToString());
    LogWriteFmt("UI ThreadException: %s", msg.c_str());
    MessageBox::Show(e->Exception->ToString(),
                     "OSDP Manager - Unhandled Error",
                     MessageBoxButtons::OK,
                     MessageBoxIcon::Error);
}

[STAThread]
int main() {
    FreeConsole();
    InitLogger();
    LogWrite("main: app started");

    Application::EnableVisualStyles();
    Application::SetCompatibleTextRenderingDefault(false);
    Application::SetUnhandledExceptionMode(UnhandledExceptionMode::CatchException);
    Application::ThreadException += gcnew ThreadExceptionEventHandler(&OnThreadException);

    LogWrite("main: launching MainForm");
    Application::Run(gcnew OsdpUI::MainForm());

    LogWrite("main: app exiting normally");
    return 0;
}
