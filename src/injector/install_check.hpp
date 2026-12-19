// Decides whether a running process is Kingdom Come: Deliverance II, from paths and image headers
// alone, so that the loader works on any install location and layout (Steam, GOG, Xbox/Game Pass,
// any drive or folder). Plain logic with no Windows calls: everything that touches the system (the
// file lookup, the path resolver) is passed in, so tests need no disk.
#pragma once
#include <cstdint>
#include <functional>
#include <string>

namespace kt::injector {

struct InstallCheck {
    bool ok = false;
    bool retry = false;      // undecided: something could not be read (yet); ask again later
    std::wstring root;       // the install: the folder that holds Data\Scripts.pak and the executable
    std::wstring exe_path;   // the executable, resolved
    std::wstring engine_path;  // the WHGame.dll the process loaded, resolved
    std::wstring reason;     // why the process was not accepted (empty when ok)
};

using FileLookup = std::function<bool(const std::wstring&)>;
// The real path of a file with every junction, symlink and substituted drive followed; empty when it
// cannot be resolved. A packaged (Game Pass) game spells its folder through a junction in the module
// list but not in the process image path: the same file under two names.
using PathResolver = std::function<std::wstring(const std::wstring&)>;

// A process is accepted when
//   1. its executable lies in an install: the executable's folder or a folder above it (at any
//      height) holds Data\Scripts.pak, and
//   2. the WHGame.dll the process loaded lies somewhere inside that same install, at any depth:
//      beside the executable, in a sub folder, in a sibling folder or in the install root.
// Paths are compared after `resolve` (when given) and ignore letter case, '\' versus '/' and the
// "\\?\" prefix. A path that cannot be resolved leaves the check undecided (`retry`).
InstallCheck verify_install(const std::wstring& exe_path, const std::wstring& whgame_path,
                            const FileLookup& file_exists, const PathResolver& resolve = {});

// "\\?\C:\Games\x" -> "C:\Games\x", "\\?\UNC\host\share\x" -> "\\host\share\x"; anything else unchanged.
std::wstring strip_extended_prefix(const std::wstring& path);

// True when `head` (the first bytes of a file) starts a 64-bit PE image: "MZ", a PE signature at
// e_lfanew, machine AMD64. The 64-bit game process cannot have loaded anything else.
bool is_pe64(const std::string& head);

// SizeOfImage from the PE headers in `head` (a 64-bit image), 0 when `head` is not one.
std::uint32_t pe_image_size(const std::string& head);

// True when two PE headers describe the same build of a 64-bit image: same machine, time stamp,
// size of image and section table. ImageBase and CheckSum are ignored on purpose: the system
// rewrites the base of an image it had to relocate, so the header in memory differs there.
// Used to tie the file we checked on disk to the image that is mapped in the process.
bool same_build(const std::string& mapped_head, const std::string& disk_head);

// Whether a module name (as the process's module list spells it, e.g. "KCD2Trainer-V2.dll") is a
// KCD2Trainer module of any version - v1 ("KCD2Trainer.dll") or v2 ("KCD2Trainer-V2.dll") alike.
// Case-insensitive prefix match on "kcd2trainer", the same rule injector.cpp's inspect() always
// used, pulled out here so it has its own name and its own test instead of being an anonymous
// inline check.
bool is_trainer_module_name(const std::wstring& module_name);

}  // namespace kt::injector
