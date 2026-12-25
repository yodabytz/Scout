// Standalone helper. Only JSON values and numeric progress cross this boundary.
#include <JavaScriptCore/JavaScript.h>
#include <sandbox.h>
#include <sys/resource.h>
#include <iostream>
#include <string>
#include <cmath>
#include <cstdlib>

static JSValueRef property(JSContextRef ctx, JSObjectRef object, const char *name)
{
    auto key = JSStringCreateWithUTF8CString(name);
    auto value = JSObjectGetProperty(ctx, object, key, nullptr);
    JSStringRelease(key);
    return value;
}

static JSValueRef progress(JSContextRef ctx, JSObjectRef, JSObjectRef, size_t count,
                           const JSValueRef values[], JSValueRef *)
{
    static int last = -1;
    if (count == 1 && JSValueIsNumber(ctx, values[0])) {
        const double value = JSValueToNumber(ctx, values[0], nullptr);
        if (std::isfinite(value) && value >= 0 && value <= 100 && int(value) > last) {
            last = int(value);
            std::cout << "{\"progress\":" << last << "}" << std::endl;
        }
    }
    return JSValueMakeUndefined(ctx);
}

int main()
{
    setenv("JSC_useJIT", "false", 1);
    rlimit cpu{15, 16};
    if (setrlimit(RLIMIT_CPU, &cpu) != 0) return 1;
    auto ctx = JSGlobalContextCreate(nullptr);
    if (!ctx || sandbox_init(kSBXProfilePureComputation, SANDBOX_NAMED, nullptr) != 0) return 2;
    std::string bytes;
    char chunk[8192];
    while (std::cin.read(chunk, sizeof(chunk)) || std::cin.gcount()) {
        bytes.append(chunk, std::cin.gcount());
        if (bytes.size() > 8 * 1024 * 1024) return 3;
    }
    auto json = JSStringCreateWithUTF8CString(bytes.c_str());
    auto envelope = JSValueMakeFromJSONString(ctx, json);
    JSStringRelease(json);
    if (!envelope || !JSValueIsObject(ctx, envelope)) return 3;
    auto object = JSValueToObject(ctx, envelope, nullptr);
    auto script = JSValueToStringCopy(ctx, property(ctx, object, "script"), nullptr);
    auto input = property(ctx, object, "input");
    JSValueProtect(ctx, input);
    auto global = JSContextGetGlobalObject(ctx);
    auto name = JSStringCreateWithUTF8CString("progress");
    JSObjectSetProperty(ctx, global, name, JSObjectMakeFunctionWithCallback(ctx, name, progress),
                        kJSPropertyAttributeReadOnly, nullptr);
    JSStringRelease(name);
    JSValueRef error = nullptr;
    JSEvaluateScript(ctx, script, nullptr, nullptr, 1, &error);
    JSStringRelease(script);
    if (error) return 4;
    auto handler = JSValueToObject(ctx, property(ctx, global, "run"), &error);
    if (error || !handler || !JSObjectIsFunction(ctx, handler)) return 4;
    auto result = JSObjectCallAsFunction(ctx, handler, nullptr, 1, &input, &error);
    if (error || !result) return 5;
    auto output = JSValueCreateJSONString(ctx, result, 0, &error);
    if (error || !output || JSStringGetLength(output) > 4 * 1024 * 1024) return 6;
    std::string buffer(JSStringGetMaximumUTF8CStringSize(output), '\0');
    size_t n = JSStringGetUTF8CString(output, buffer.data(), buffer.size());
    if (!n || n > 4 * 1024 * 1024) return 6;
    std::cout << "{\"result\":"; std::cout.write(buffer.data(), n - 1); std::cout << "}" << std::endl;
    return 0;
}
