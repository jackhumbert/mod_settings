#include <Registrar.hpp>
#include <RED4ext/Relocation.hpp>
#include <Windows.h>
#include <array>
#include <cstring>

// Gamepad buttons can be bound: the key listener of a keybinding setting ignores every gamepad key
// (EInputKey 136 to 155) unless the test that skips them is removed.
//
// Until 2.5 that test was its own function, bool ink::SkipKey(EInputKey) (3298233196), hooked here to answer false for
// gamepad keys. 2.51 inlined it into its one caller, the listener's callback (the lambda behind
// ink::SettingsSelectorControllerKeyBinding::ListenForInput, 3729004759):
//
//   lea eax, [rbx-88h] ; cmp eax, 13h ; jbe skip      key 136..155 is skipped
//   lea eax, [rbx-0FFh]; cmp eax, 1   ; jbe skip      the other two ranges stay skipped
//
// The first jbe becomes two nops, which is what the hook did. The bytes are checked first; if the game's code differs,
// nothing is written and the feature stays off.
namespace {
constexpr uint32_t ListenForInputCallbackHash = 3729004759;
constexpr size_t SearchLength = 0x200;
// lea eax, [r?-88h]; cmp eax, 13h; jbe short
constexpr std::array<int, 10> Pattern = {0x8D, -1, 0x78, 0xFF, 0xFF, 0xFF, 0x83, 0xF8, 0x13, 0x76};

struct GamepadKeyBindingPatch : ModModule {
  uint8_t *m_branch = nullptr;
  std::array<uint8_t, 2> m_original{};

  static uint8_t *Find(uint8_t *aStart) {
    for (size_t i = 0; i + Pattern.size() + 1 <= SearchLength; i++) {
      bool match = true;
      for (size_t j = 0; j < Pattern.size() && match; j++) {
        match = Pattern[j] < 0 || aStart[i + j] == Pattern[j];
      }
      if (match) {
        return aStart + i + Pattern.size() - 1; // the jbe
      }
    }
    return nullptr;
  }

  static bool Write(uint8_t *aAddress, const uint8_t *aBytes, size_t aSize) {
    DWORD old;
    if (!VirtualProtect(aAddress, aSize, PAGE_EXECUTE_READWRITE, &old)) {
      return false;
    }
    std::memcpy(aAddress, aBytes, aSize);
    VirtualProtect(aAddress, aSize, old, &old);
    FlushInstructionCache(GetCurrentProcess(), aAddress, aSize);
    return true;
  }

  void Load(const RED4ext::Sdk *aSdk, RED4ext::PluginHandle aHandle) override {
    auto callback = reinterpret_cast<uint8_t *>(RED4ext::UniversalRelocBase::Resolve(ListenForInputCallbackHash));
    auto branch = callback ? Find(callback) : nullptr;
    if (!branch) {
      aSdk->logger->Warn(aHandle, "Gamepad key binding: the key listener's gamepad test was not found; gamepad buttons "
                                  "cannot be bound");
      return;
    }
    std::memcpy(m_original.data(), branch, m_original.size());
    const uint8_t nops[2] = {0x90, 0x90};
    if (Write(branch, nops, sizeof(nops))) {
      m_branch = branch;
      aSdk->logger->InfoF(aHandle, "Gamepad key binding: patched the key listener at 0x%llX",
                          static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(branch)));
    } else {
      aSdk->logger->Warn(aHandle, "Gamepad key binding: could not write the key listener; gamepad buttons cannot be bound");
    }
  }

  void Unload(const RED4ext::Sdk *, RED4ext::PluginHandle) override {
    if (m_branch) {
      Write(m_branch, m_original.data(), m_original.size());
      m_branch = nullptr;
    }
  }
};

REGISTER_MODULE(GamepadKeyBindingPatch);
} // namespace
