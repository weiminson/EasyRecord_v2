#include "Shortcut.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>

#include <shlobj.h>
#include <objbase.h>

namespace er {

QString createDesktopShortcut() {
    PWSTR desktop = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_Desktop, 0, nullptr, &desktop)))
        return QStringLiteral("Could not locate the desktop folder");
    const QString dir = QString::fromWCharArray(desktop);
    CoTaskMemFree(desktop);

    const QString linkPath = QDir(dir).filePath(QStringLiteral("EasyRecord.lnk"));
    const QString exe = QCoreApplication::applicationFilePath();
    QFile::remove(linkPath);

    const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    IShellLinkW* shell = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&shell));
    if (FAILED(hr) || !shell) {
        if (SUCCEEDED(init)) CoUninitialize();
        return QStringLiteral("Could not create a shortcut");
    }
    shell->SetPath(reinterpret_cast<LPCWSTR>(exe.utf16()));
    shell->SetWorkingDirectory(reinterpret_cast<LPCWSTR>(QCoreApplication::applicationDirPath().utf16()));
    shell->SetDescription(L"EasyRecord screen capture tool");
    shell->SetIconLocation(reinterpret_cast<LPCWSTR>(exe.utf16()), 0);

    IPersistFile* file = nullptr;
    hr = shell->QueryInterface(IID_PPV_ARGS(&file));
    if (SUCCEEDED(hr) && file) {
        hr = file->Save(reinterpret_cast<LPCWSTR>(linkPath.utf16()), TRUE);
        file->Release();
    }
    shell->Release();
    if (SUCCEEDED(init)) CoUninitialize();
    if (FAILED(hr)) return QStringLiteral("Failed to save the desktop shortcut");
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return linkPath;
}

}  // namespace er
