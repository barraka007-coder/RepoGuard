#include "folder_dialog.hpp"

#include <shlobj.h>
#include <shobjidl.h>
#include <wrl/client.h>
#include <wrl/implements.h>
#include <memory>

namespace rg {
namespace {
using Microsoft::WRL::ClassicCom;
using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Make;
using Microsoft::WRL::RuntimeClass;
using Microsoft::WRL::RuntimeClassFlags;

void require(HRESULT result) {
    if (FAILED(result)) throw Failed("folder dialog");
}

struct Apartment {
    Apartment() { require(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE)); }
    ~Apartment() { CoUninitialize(); }
};

std::optional<fs::path> shell_path(IShellItem* item) {
    PWSTR name = nullptr;
    if (FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &name))) return {};
    const std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> owned(name, CoTaskMemFree);
    return local_path(fs::path(owned.get()));
}

class LocalFolders final : public RuntimeClass<RuntimeClassFlags<ClassicCom>, IFileDialogEvents> {
    ComPtr<IShellItem> computer_;
    const wchar_t* restriction_;
    bool file_;

    void explain(IFileDialog* dialog) const {
        ComPtr<IOleWindow> window;
        HWND hwnd = nullptr;
        if (SUCCEEDED(dialog->QueryInterface(IID_PPV_ARGS(&window))) &&
            SUCCEEDED(window->GetWindow(&hwnd)) && hwnd) {
            MessageBoxW(hwnd, restriction_, L"RepoGuard", MB_OK | MB_ICONINFORMATION);
        }
    }

public:
    LocalFolders(const wchar_t* restriction, bool file) : restriction_(restriction), file_(file) {
        SHGetKnownFolderItem(FOLDERID_ComputerFolder, KF_FLAG_DEFAULT, nullptr, IID_PPV_ARGS(&computer_));
    }

    HRESULT STDMETHODCALLTYPE OnFolderChanging(IFileDialog* dialog, IShellItem* folder) noexcept override {
        try {
            const auto path = shell_path(folder);
            if (path && open(*path).type == Entry::directory) return S_OK;
            int order = 0;
            if (computer_ && SUCCEEDED(folder->Compare(computer_.Get(), SICHINT_CANONICAL, &order)) && !order)
                return S_OK;
            explain(dialog);
        } catch (...) {}
        return E_ACCESSDENIED;
    }

    HRESULT STDMETHODCALLTYPE OnFileOk(IFileDialog* dialog) noexcept override {
        try {
            ComPtr<IShellItem> selected;
            if (SUCCEEDED(dialog->GetResult(&selected))) {
                const auto path = shell_path(selected.Get());
                if (path && path->has_relative_path() &&
                    open(*path).type == (file_ ? Entry::file : Entry::directory)) return S_OK;
            }
            explain(dialog);
        } catch (...) {}
        return S_FALSE;
    }

    HRESULT STDMETHODCALLTYPE OnFolderChange(IFileDialog*) noexcept override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE OnSelectionChange(IFileDialog*) noexcept override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE OnShareViolation(IFileDialog*, IShellItem*, FDE_SHAREVIOLATION_RESPONSE*) noexcept override {
        return E_NOTIMPL;
    }
    HRESULT STDMETHODCALLTYPE OnTypeChange(IFileDialog*) noexcept override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE OnOverwrite(IFileDialog*, IShellItem*, FDE_OVERWRITE_RESPONSE*) noexcept override {
        return E_NOTIMPL;
    }
};
}

static std::optional<fs::path> choose_local(HWND owner, const fs::path& initial,
                                         const wchar_t* title, const wchar_t* scope_message, bool file) {
    const Apartment apartment;
    ComPtr<IFileOpenDialog> dialog;
    require(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)));
    FILEOPENDIALOGOPTIONS flags = 0;
    require(dialog->GetOptions(&flags));
    require(dialog->SetOptions(flags | (file ? FOS_FILEMUSTEXIST : FOS_PICKFOLDERS) |
                               FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST | FOS_NOCHANGEDIR |
                               FOS_DONTADDTORECENT | FOS_NODEREFERENCELINKS | FOS_HIDEPINNEDPLACES));
    if (file) {
        const COMDLG_FILTERSPEC executable{L"Codex (*.exe)", L"*.exe"};
        require(dialog->SetFileTypes(1, &executable));
    }
    require(dialog->SetTitle(title));

    ComPtr<IShellItem> folder;
    auto start = local_path(initial);
    if (file && start && open(*start).type == Entry::file) {
        require(dialog->SetFileName(start->filename().c_str()));
        start = start->parent_path();
    }
    if (!start || open(*start).type != Entry::directory) start = executable_directory().root_path();
    if (open(*start).type != Entry::directory) throw Failed("folder dialog start");
    require(SHCreateItemFromParsingName(start->c_str(), nullptr, IID_PPV_ARGS(&folder)));
    require(dialog->SetFolder(folder.Get()));

    auto events = Make<LocalFolders>(scope_message, file);
    if (!events) throw Failed("folder dialog events");
    DWORD cookie{};
    require(dialog->Advise(events.Get(), &cookie));
    const auto shown = dialog->Show(owner);
    dialog->Unadvise(cookie);
    if (shown == HRESULT_FROM_WIN32(ERROR_CANCELLED)) return {};
    require(shown);

    ComPtr<IShellItem> selected;
    require(dialog->GetResult(&selected));
    const auto path = shell_path(selected.Get());
    if (!path || !path->has_relative_path() || open(*path).type != (file ? Entry::file : Entry::directory))
        throw Failed("folder dialog result");
    return path;
}
std::optional<fs::path> choose_local_folder(HWND owner, const fs::path& initial,
                                          const wchar_t* title, const wchar_t* scope_message) {
    return choose_local(owner, initial, title, scope_message, false);
}
std::optional<fs::path> choose_agent_file(HWND owner, const fs::path& initial,
                                        const wchar_t* title, const wchar_t* scope_message) {
    return choose_local(owner, initial, title, scope_message, true);
}
}
