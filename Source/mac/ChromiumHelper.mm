#include "include/cef_app.h"
#include "include/wrapper/cef_library_loader.h"
#include "ChromiumApp.h"

// Helper processes only. The framework load has to outlive CefExecuteProcess.
int main (int argc, char* argv[])
{
    CefScopedLibraryLoader libraryLoader;

    if (! libraryLoader.LoadInHelper())
        return 1;

    return bugCefExecuteHelper (argc, argv);
}
