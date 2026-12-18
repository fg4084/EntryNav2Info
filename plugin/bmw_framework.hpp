// Minimal declarations for the EntryNav2 head unit's plugin app ABI.
// The runtime libraries are supplied by the head unit; this project does not
// ship or reimplement them. Only the names and layouts needed by the plugin
// are declared here so that the generated C++ symbols match the car's ABI.
#ifndef ENTRYNAV2INFO_PLUGIN_ABI_HPP
#define ENTRYNAV2INFO_PLUGIN_ABI_HPP

#include <stddef.h>

namespace bmw {

class IDispatcher;
class Bundle;
class Runnable;

enum RHMIInterfaceVersion { RHMI_INTERFACE_VERSION_1 = 1 };

template <typename T>
class BasicString {
public:
    explicit BasicString(const T* s);
    BasicString(const BasicString& other);
    ~BasicString();
    const T* raw() const { return m_data; }
private:
    T* m_data;
};

// Opaque binary picture container used by updateModel().
class BufferStream {
public:
    ~BufferStream();
};

class Image {
public:
    Image(const unsigned char* data, unsigned size);
private:
    unsigned char m_storage[64];
};

class Parcel;

class TextID {
public:
    explicit TextID(unsigned id);
private:
    unsigned m_id;
    unsigned m_type;
};

template <typename R, typename A1, typename A2, typename A3, typename A4>
struct Delegate {
    void* object;
    R (*stub)(void* object, A1 a1);
};

typedef Delegate<bool, const BasicString<unsigned short>&, void, void, void> CdsDelegate;
typedef Delegate<bool, const Parcel&, void, void, void> ActionDelegate;

static const size_t kPluginAppStorage = 0x200;

class PluginApp {
public:
    PluginApp(IDispatcher& dispatcher, BasicString<char> name, unsigned major, unsigned minor,
              RHMIInterfaceVersion rhmi, const Bundle& params, const Bundle& config);
    void post(Runnable* runnable, unsigned delayMs);
    void updateModel(unsigned modelId, const Image& image);
    void updateModel(unsigned modelId, const TextID& text);
    void addHandler(unsigned actionId, const ActionDelegate& handler);
    void triggerEvent(unsigned eventId);
    void cdsAddPropertyChangedEventHandler(BasicString<char>& property, unsigned id, const CdsDelegate& handler);
    bool onInit();
    void onFinalize();
private:
    unsigned char m_storage[kPluginAppStorage];
};

} // namespace bmw

// Positions of the hooks in bmw::PluginApp's vtable.
namespace ga {
enum { kSlotOnError = 21, kSlotOnInit = 22, kSlotOnFinalize = 23, kVtblSlots = 34 };
}

#endif
