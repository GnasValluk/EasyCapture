#include "creds.h"

#include <wincred.h>

namespace ec {

namespace {

// The key is stored as raw UTF-16 so no encoding round-trip can corrupt it.
// CRED_MAX_CREDENTIAL_BLOB_SIZE (5 * 512) is far above any real stream key.
bool ToBlob(const std::wstring& secret, std::vector<BYTE>* blob) {
    const size_t bytes = secret.size() * sizeof(wchar_t);
    if (bytes == 0 || bytes > CRED_MAX_CREDENTIAL_BLOB_SIZE) return false;
    blob->resize(bytes);
    memcpy(blob->data(), secret.data(), bytes);
    return true;
}

bool FromBlob(const std::vector<BYTE>& blob, std::wstring* secret) {
    if (blob.size() < sizeof(wchar_t) || blob.size() % sizeof(wchar_t) != 0) return false;
    secret->assign(reinterpret_cast<const wchar_t*>(blob.data()),
                   blob.size() / sizeof(wchar_t));
    return true;
}

} // namespace

bool SaveSecret(const std::wstring& target, const std::wstring& secret) {
    std::vector<BYTE> blob;
    if (!ToBlob(secret, &blob)) return false;

    CREDENTIALW cred{};
    cred.Type = CRED_TYPE_GENERIC;
    cred.TargetName = const_cast<LPWSTR>(target.c_str());
    cred.Comment = const_cast<LPWSTR>(L"EasyCapture stream key");
    cred.CredentialBlobSize = (DWORD)blob.size();
    cred.CredentialBlob = blob.data();
    cred.Persist = CRED_PERSIST_LOCAL_MACHINE;
    cred.UserName = const_cast<LPWSTR>(L"EasyCapture");

    if (!CredWriteW(&cred, 0)) {
        LogLine(L"CredWrite(%ls) failed: %lu", target.c_str(), GetLastError());
        return false;
    }
    return true;
}

bool LoadSecret(const std::wstring& target, std::wstring* secret) {
    if (secret) secret->clear();
    PCREDENTIALW cred = nullptr;
    if (!CredReadW(target.c_str(), CRED_TYPE_GENERIC, 0, &cred) || !cred) return false;

    std::vector<BYTE> blob(cred->CredentialBlobSize);
    if (blob.size() > 0) memcpy(blob.data(), cred->CredentialBlob, blob.size());
    CredFree(cred);

    std::wstring value;
    if (!FromBlob(blob, &value)) return false;
    if (secret) *secret = std::move(value);
    return true;
}

bool DeleteSecret(const std::wstring& target) {
    return CredDeleteW(target.c_str(), CRED_TYPE_GENERIC, 0) != FALSE;
}

bool HasSecret(const std::wstring& target) {
    std::wstring value;
    return LoadSecret(target, &value) && !value.empty();
}

} // namespace ec
