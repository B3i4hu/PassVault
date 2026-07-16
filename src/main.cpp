// main.cpp — PassVault application entry point.
//
// Currently GUI-only; no CLI mode. We don't parse argv because the app uses
// a file picker to choose a vault.

#include "ui/app.h"

#include <Windows.h>

#include <cstdlib>

int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
    passvault::ui::App app;
    return app.run();
}

// Provide a regular `main` too so console-based testing works.
int main() {
    passvault::ui::App app;
    return app.run();
}
