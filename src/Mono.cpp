// Loads the managed helper (OperatorFix.Managed.dll, next to this DLL) into the game.
//
// Unity resolves its mono functions with GetProcAddress at start-up; we hand back our own
// mono_runtime_invoke. The first time Unity calls a script message (Awake / Start / Update ...)
// the engine and the first scene are up, so we load our assembly there, on the main thread, and
// call OperatorFix.Loader.Init(), which adds a persistent MonoBehaviour that does the fixing.
// The helper reaches back into this DLL through two internal calls: Log and Setting.
#include "Common.h"

#include <string.h>

namespace {

typedef void MonoDomain;
typedef void MonoAssembly;
typedef void MonoImage;
typedef void MonoClass;
typedef void MonoMethod;
typedef void MonoObject;
typedef void MonoString;

typedef MonoObject* (*runtime_invoke_t)(MonoMethod*, void*, void**, MonoObject**);
typedef MonoDomain* (*domain_get_t)();
typedef MonoAssembly* (*domain_assembly_open_t)(MonoDomain*, const char*);
typedef MonoImage* (*assembly_get_image_t)(MonoAssembly*);
typedef MonoClass* (*class_from_name_t)(MonoImage*, const char*, const char*);
typedef MonoMethod* (*class_get_method_from_name_t)(MonoClass*, const char*, int);
typedef const char* (*method_get_name_t)(MonoMethod*);
typedef void (*add_internal_call_t)(const char*, const void*);
typedef char* (*string_to_utf8_t)(MonoString*);
typedef void (*free_t)(void*);
typedef MonoString* (*object_to_string_t)(MonoObject*, MonoObject**);

runtime_invoke_t real_invoke;
domain_get_t domain_get;
domain_assembly_open_t domain_assembly_open;
assembly_get_image_t assembly_get_image;
class_from_name_t class_from_name;
class_get_method_from_name_t class_get_method_from_name;
method_get_name_t method_get_name;
add_internal_call_t add_internal_call;
string_to_utf8_t string_to_utf8;
free_t mono_free_fn;
object_to_string_t object_to_string;

volatile LONG g_started;  // 0 = not yet, 1 = loading / done

// ---- internal calls used by the managed helper
void __cdecl IC_Log(MonoString* s)
{
    if (!s || !string_to_utf8) return;
    char* u = string_to_utf8(s);
    Log("[helper] %s", u);
    if (mono_free_fn) mono_free_fn(u);
}

int __cdecl IC_Setting(MonoString* s)
{
    if (!s || !string_to_utf8) return 0;
    char* u = string_to_utf8(s);
    int r = 0;
    if (!strcmp(u, "Picture")) r = g_settings.picture;
    else if (!strcmp(u, "Debug")) r = g_settings.debug ? 1 : 0;
    if (mono_free_fn) mono_free_fn(u);
    return r;
}

template <class T> void Resolve(HMODULE mono, T& fn, const char* name)
{
    if (!fn && mono) fn = (T)GetProcAddress(mono, name);
}

void LoadHelper()
{
    // Functions Unity never looked up itself come straight from mono.dll.
    HMODULE mono = GetModuleHandleW(L"mono.dll");
    Resolve(mono, domain_get, "mono_domain_get");
    Resolve(mono, domain_assembly_open, "mono_domain_assembly_open");
    Resolve(mono, assembly_get_image, "mono_assembly_get_image");
    Resolve(mono, class_from_name, "mono_class_from_name");
    Resolve(mono, class_get_method_from_name, "mono_class_get_method_from_name");
    Resolve(mono, add_internal_call, "mono_add_internal_call");
    Resolve(mono, string_to_utf8, "mono_string_to_utf8");
    Resolve(mono, mono_free_fn, "mono_free");
    Resolve(mono, object_to_string, "mono_object_to_string");
    if (!domain_get || !domain_assembly_open || !assembly_get_image || !class_from_name ||
        !class_get_method_from_name || !add_internal_call) {
        Log("Mono: a needed mono function was not resolved; helper not loaded");
        return;
    }
    add_internal_call("OperatorFix.Native::Log", (const void*)IC_Log);
    add_internal_call("OperatorFix.Native::Setting", (const void*)IC_Setting);

    char path[MAX_PATH * 3];
    WideCharToMultiByte(CP_UTF8, 0, g_dir, -1, path, sizeof(path) - 40, nullptr, nullptr);
    strcat_s(path, "OperatorFix.Managed.dll");
    MonoAssembly* asm_ = domain_assembly_open(domain_get(), path);
    if (!asm_) { Log("Mono: could not load %s", path); return; }
    MonoClass* cls = class_from_name(assembly_get_image(asm_), "OperatorFix", "Loader");
    MonoMethod* init = cls ? class_get_method_from_name(cls, "Init", 0) : nullptr;
    if (!init) { Log("Mono: OperatorFix.Loader.Init not found"); return; }
    MonoObject* exc = nullptr;
    real_invoke(init, nullptr, nullptr, &exc);
    if (exc) {
        MonoObject* exc2 = nullptr;
        MonoString* str = object_to_string ? object_to_string(exc, &exc2) : nullptr;
        char* u = (str && string_to_utf8) ? string_to_utf8(str) : nullptr;
        Log("Mono: helper Init threw: %s", u ? u : "(no message)");
        if (u && mono_free_fn) mono_free_fn(u);
        return;
    }
    Log("Mono: helper loaded");
}

MonoObject* Invoke_Hook(MonoMethod* method, void* obj, void** params, MonoObject** exc)
{
    if (!g_started && !method_get_name) {
        HMODULE mono = GetModuleHandleW(L"mono.dll");
        Resolve(mono, method_get_name, "mono_method_get_name");
    }
    if (!g_started && method_get_name) {
        const char* n = method_get_name(method);
        if (n && (!strcmp(n, "Awake") || !strcmp(n, "Start") || !strcmp(n, "OnEnable") || !strcmp(n, "Update")) &&
            InterlockedExchange(&g_started, 1) == 0) {
            Log("Mono: first script message (%s), loading helper", n);
            LoadHelper();
        }
    }
    return real_invoke(method, obj, params, exc);
}

}  // namespace

FARPROC MonoWrapImport(const char* name, FARPROC real)
{
    if (name[0] != 'm' || strncmp(name, "mono_", 5) != 0) return nullptr;
    const char* n = name + 5;
    if (!strcmp(n, "runtime_invoke")) { real_invoke = (runtime_invoke_t)real; return (FARPROC)Invoke_Hook; }
    // Remember the others for our own use; Unity gets the real functions.
    if (!strcmp(n, "domain_get")) domain_get = (domain_get_t)real;
    else if (!strcmp(n, "domain_assembly_open")) domain_assembly_open = (domain_assembly_open_t)real;
    else if (!strcmp(n, "assembly_get_image")) assembly_get_image = (assembly_get_image_t)real;
    else if (!strcmp(n, "class_from_name")) class_from_name = (class_from_name_t)real;
    else if (!strcmp(n, "class_get_method_from_name")) class_get_method_from_name = (class_get_method_from_name_t)real;
    else if (!strcmp(n, "method_get_name")) method_get_name = (method_get_name_t)real;
    else if (!strcmp(n, "add_internal_call")) add_internal_call = (add_internal_call_t)real;
    else if (!strcmp(n, "string_to_utf8")) string_to_utf8 = (string_to_utf8_t)real;
    else if (!strcmp(n, "free")) mono_free_fn = (free_t)real;
    else if (!strcmp(n, "object_to_string")) object_to_string = (object_to_string_t)real;
    return nullptr;
}
