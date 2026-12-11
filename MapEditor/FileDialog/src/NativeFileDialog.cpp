#include "NativeFileDialog.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <commdlg.h>
#endif

namespace g2d {

#ifdef _WIN32

bool hasNativeFileDialog() { return true; }

std::optional<std::filesystem::path> pickImageFile(const std::filesystem::path& startDirectory)
{
	wchar_t fileName[MAX_PATH * 4] = L"";
	const std::wstring initialDirectory = startDirectory.wstring();
	OPENFILENAMEW dialog{};
	dialog.lStructSize = sizeof(dialog);
	dialog.hwndOwner = GetActiveWindow();
	dialog.lpstrFilter = L"Images (*.png;*.bmp;*.tga;*.jpg;*.jpeg;*.gif)\0*.png;*.bmp;*.tga;*.jpg;*.jpeg;*.gif\0"
	                     L"All files (*.*)\0*.*\0";
	dialog.lpstrFile = fileName;
	dialog.nMaxFile = DWORD(std::size(fileName));
	dialog.lpstrInitialDir = initialDirectory.empty() ? nullptr : initialDirectory.c_str();
	dialog.lpstrTitle = L"Import image";
	dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_HIDEREADONLY;
	if (!GetOpenFileNameW(&dialog)) {
		return std::nullopt;
	}
	return std::filesystem::path(fileName);
}

#else

bool hasNativeFileDialog() { return false; }

std::optional<std::filesystem::path> pickImageFile(const std::filesystem::path& /*startDirectory*/)
{
	return std::nullopt;
}

#endif

} // namespace g2d
