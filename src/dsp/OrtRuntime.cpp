#include "OrtRuntime.h"
#include <onnxruntime_cxx_api.h>

#if JUCE_WINDOWS
 #include <windows.h>
#endif

namespace frts::ort
{
namespace
{
    juce::File moduleDir()
    {
       #if JUCE_WINDOWS
        HMODULE h = nullptr;
        if (GetModuleHandleExW (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS
                                    | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                (LPCWSTR) &moduleDir, &h) != 0)
        {
            wchar_t buf[MAX_PATH] = {};
            if (GetModuleFileNameW (h, buf, MAX_PATH) > 0)
                return juce::File (juce::String (buf)).getParentDirectory();
        }
       #endif
        return {};
    }
}

juce::String ensureLoaded()
{
   #if JUCE_WINDOWS
    static juce::CriticalSection lock;
    static juce::String outcome;
    static bool done = false;

    const juce::ScopedLock sl (lock);
    if (done)
        return outcome;

    done = true;

    const auto dir = moduleDir();
    if (dir == juce::File())
    {
        outcome = "runtime missing";
        return outcome;
    }

    const auto dll = dir.getChildFile ("onnxruntime.dll");
    if (! dll.existsAsFile())
    {
        outcome = "runtime missing";
        return outcome;
    }

    const auto path = dll.getFullPathName();
    HMODULE h = LoadLibraryExW (path.toWideCharPointer(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (h == nullptr)
    {
        outcome = "runtime missing";
        return outcome;
    }

    using GetBaseFn = const OrtApiBase* (ORT_API_CALL*) (void);
    auto getBase = (GetBaseFn) (void*) GetProcAddress (h, "OrtGetApiBase");
    if (getBase == nullptr)
    {
        outcome = "runtime missing";
        return outcome;
    }

    const OrtApiBase* base = getBase();
    if (base == nullptr)
    {
        outcome = "runtime missing";
        return outcome;
    }

    const OrtApi* api = base->GetApi (ORT_API_VERSION);
    if (api == nullptr)
    {
        // the DLL beside the module is older than the headers it was built against
        outcome = "runtime old";
        return outcome;
    }

    Ort::InitApi (api);
    outcome = {};
    return outcome;
   #else
    return {};
   #endif
}
}
