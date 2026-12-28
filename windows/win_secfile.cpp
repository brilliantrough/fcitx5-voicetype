#include "win_secfile.h"
#include <aclapi.h>
#include <memory>
#include <objbase.h>
#include <vector>
#include <windows.h>

namespace vt {
namespace {
using Path = std::filesystem::path;
struct Close {
  void operator()(HANDLE h) const { CloseHandle(h); }
};
using Handle = std::unique_ptr<void, Close>;
Handle openFile(const Path &path, DWORD access, DWORD flags) {
  const DWORD share = (flags & FILE_FLAG_BACKUP_SEMANTICS)
                          ? FILE_SHARE_READ | FILE_SHARE_WRITE
                          : FILE_SHARE_READ;
  auto h = CreateFileW(path.c_str(), access, share, nullptr, OPEN_EXISTING,
                       flags | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
  return Handle(h == INVALID_HANDLE_VALUE ? nullptr : h);
}

bool plain(HANDLE file, bool directory) {
  BY_HANDLE_FILE_INFORMATION info{};
  return GetFileInformationByHandle(file, &info) &&
         !(info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) &&
         ((info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) == directory;
}

struct Security {
  alignas(TOKEN_USER) BYTE user[sizeof(TOKEN_USER) + SECURITY_MAX_SID_SIZE]{};
  alignas(ACL) BYTE
      acl[sizeof(ACL) + sizeof(ACCESS_ALLOWED_ACE) + SECURITY_MAX_SID_SIZE]{};
  SECURITY_DESCRIPTOR descriptor{};
  SECURITY_ATTRIBUTES attributes{sizeof(SECURITY_ATTRIBUTES), &descriptor,
                                 FALSE};
  PSID sid() { return reinterpret_cast<TOKEN_USER *>(user)->User.Sid; }
  bool init() {
    HANDLE raw = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &raw))
      return false;
    Handle token(raw);
    DWORD needed = 0;
    auto list = reinterpret_cast<PACL>(acl);
    // SE_DACL_PROTECTED is the creation-time equivalent of
    // PROTECTED_DACL_SECURITY_INFORMATION. Never publish an inherited ACL.
    return GetTokenInformation(raw, TokenUser, user, sizeof(user), &needed) &&
           InitializeAcl(list, sizeof(acl), ACL_REVISION) &&
           AddAccessAllowedAce(list, ACL_REVISION, FILE_ALL_ACCESS, sid()) &&
           InitializeSecurityDescriptor(&descriptor,
                                        SECURITY_DESCRIPTOR_REVISION) &&
           SetSecurityDescriptorOwner(&descriptor, sid(), FALSE) &&
           SetSecurityDescriptorDacl(&descriptor, TRUE, list, FALSE) &&
           SetSecurityDescriptorControl(&descriptor, SE_DACL_PROTECTED,
                                        SE_DACL_PROTECTED);
  }
  bool privateAcl(HANDLE file) {
    PSID owner = nullptr;
    PACL list = nullptr;
    PSECURITY_DESCRIPTOR sd = nullptr;
    if (GetSecurityInfo(file, SE_FILE_OBJECT,
                        OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION,
                        &owner, nullptr, &list, nullptr, &sd) != ERROR_SUCCESS)
      return false;
    auto release = [](void *memory) { LocalFree(static_cast<HLOCAL>(memory)); };
    std::unique_ptr<void, decltype(release)> descriptorOwner(sd, release);
    SECURITY_DESCRIPTOR_CONTROL control = 0;
    DWORD revision = 0;
    if (!owner || !EqualSid(owner, sid()) || !list || !IsValidAcl(list) ||
        !GetSecurityDescriptorControl(sd, &control, &revision) ||
        !(control & SE_DACL_PROTECTED))
      return false;
    void *ptr = nullptr;
    if (list->AceCount != 1 || !GetAce(list, 0, &ptr))
      return false;
    const auto ace = static_cast<ACCESS_ALLOWED_ACE *>(ptr);
    return ace->Header.AceType == ACCESS_ALLOWED_ACE_TYPE &&
           ace->Header.AceFlags == 0 && ace->Mask == FILE_ALL_ACCESS &&
           EqualSid(&ace->SidStart, sid());
  }
};

bool valid(const Path &path) {
  if (!path.is_absolute() || path.root_name().native().size() != 2 ||
      !path.has_filename())
    return false;
  for (const auto &part : path.relative_path()) {
    const auto &name = part.native();
    if (name.empty() ||
        name.find_first_of(L":\0", 0, 2) != std::wstring::npos ||
        name.back() == L'.' || name.back() == L' ')
      return false;
  }
  return true;
}

// Keep ancestors open without FILE_SHARE_DELETE during inspection and
// replacement.
bool pin(const Path &path, std::vector<Handle> &parents, Security &security,
         bool create = false) {
  if (!valid(path))
    return false;
  Path cursor = path.root_path();
  for (const auto &part : path.parent_path().relative_path()) {
    cursor /= part;
    const bool missing =
        create && cursor == path.parent_path() &&
        GetFileAttributesW(cursor.c_str()) == INVALID_FILE_ATTRIBUTES &&
        GetLastError() == ERROR_FILE_NOT_FOUND;
    if (missing && !CreateDirectoryW(cursor.c_str(), &security.attributes))
      return false;
    // A user-selected export directory need not be owned by VoiceType.
    const bool privateDir =
        missing || (cursor == path.parent_path() &&
                    (_wcsicmp(part.c_str(), L"VoiceType") == 0 ||
                     _wcsicmp(part.c_str(), L"conflicts") == 0)) ||
        (cursor == path.parent_path().parent_path() &&
         _wcsicmp(path.parent_path().filename().c_str(), L"conflicts") == 0 &&
         _wcsicmp(part.c_str(), L"VoiceType") == 0);
    auto dir =
        openFile(cursor, FILE_READ_ATTRIBUTES | (privateDir ? READ_CONTROL : 0),
                 FILE_FLAG_BACKUP_SEMANTICS);
    if (!dir || !plain(dir.get(), true) ||
        (privateDir && !security.privateAcl(dir.get())))
      return false;
    parents.push_back(std::move(dir));
  }
  return true;
}

Handle checked(const Path &path, Security &security) {
  auto file = openFile(path, GENERIC_READ | READ_CONTROL, 0);
  if (!file || !plain(file.get(), false) || !security.privateAcl(file.get()))
    return {};
  return file;
}
} // namespace

bool hasReparsePoint(const Path &path) {
  if (!valid(path))
    return true;
  Path cursor = path.root_path();
  for (const auto &part : path.relative_path()) {
    cursor /= part;
    const DWORD attributes = GetFileAttributesW(cursor.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES)
      return GetLastError() != ERROR_FILE_NOT_FOUND &&
             GetLastError() != ERROR_PATH_NOT_FOUND;
    if (attributes & FILE_ATTRIBUTE_REPARSE_POINT)
      return true;
  }
  return false;
}

bool ensureConflictDirectory(const Path &path, std::string &error) {
  Security security;
  std::vector<Handle> parents;
  if (_wcsicmp(path.filename().c_str(), L"conflicts") == 0 && security.init() &&
      pin(path / L"entry", parents, security, true))
    return true;
  error = "冲突目录不是私有目录或包含重解析点";
  return false;
}

bool verifyPrivateFile(const Path &path, std::string &error) {
  Security security;
  std::vector<Handle> parents;
  error.clear();
  if (security.init() && pin(path, parents, security) &&
      checked(path, security))
    return true;
  error = "配置路径、文件所有者或私有 DACL 检查失败";
  return false;
}

bool readPrivateFile(const Path &path, std::string &bytes, std::string &error) {
  Security security;
  std::vector<Handle> parents;
  bytes.clear();
  error = "无法安全读取配置，请检查路径和私有 DACL";
  if (!security.init() || !pin(path, parents, security))
    return false;
  auto file = checked(path, security);
  LARGE_INTEGER size{};
  if (!file || !GetFileSizeEx(file.get(), &size) || size.QuadPart < 0 ||
      size.QuadPart > MAXDWORD)
    return false;
  std::string data(static_cast<size_t>(size.QuadPart), '\0');
  DWORD count = 0;
  if (!ReadFile(file.get(), data.data(), static_cast<DWORD>(data.size()),
                &count, nullptr) ||
      count != data.size())
    return false;
  bytes.swap(data);
  error.clear();
  return true;
}

bool writePrivateFileAtomic(const Path &path, std::string_view bytes,
                            std::string &error) {
  Security security;
  std::vector<Handle> parents;
  error = "配置路径或私有 DACL 不安全";
  if (bytes.size() > MAXDWORD || !security.init() ||
      !pin(path, parents, security, true))
    return false;
  if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) {
    if (!checked(path, security))
      return false;
  } else if (GetLastError() != ERROR_FILE_NOT_FOUND) {
    return false;
  }
  error = "无法创建私有临时文件";
  GUID id{};
  wchar_t name[40]{};
  if (FAILED(CoCreateGuid(&id)) || !StringFromGUID2(id, name, 40))
    return false;
  const auto temp = path.parent_path() / name;
  auto file = CreateFileW(temp.c_str(), GENERIC_WRITE | READ_CONTROL, 0,
                          &security.attributes, CREATE_NEW,
                          FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
  if (file == INVALID_HANDLE_VALUE)
    return false;
  DWORD written = 0;
  bool ok = plain(file, false) && security.privateAcl(file) &&
            WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()),
                      &written, nullptr) &&
            written == bytes.size() && FlushFileBuffers(file);
  if (!CloseHandle(file) || !ok || hasReparsePoint(path) ||
      !MoveFileExW(temp.c_str(), path.c_str(),
                   MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
    DeleteFileW(temp.c_str());
    error = "无法写入或原子替换配置";
    return false;
  }
  return verifyPrivateFile(path, error);
}
} // namespace vt
