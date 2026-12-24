// MIT License
//
// Copyright (c) 2018-2026 Jakub Melka and Contributors
//
// Permission is hereby granted, free of charge, to any person obtaining a copy
// of this software and associated documentation files (the "Software"), to deal
// in the Software without restriction, including without limitation the rights
// to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
// copies of the Software, and to permit persons to whom the Software is
// furnished to do so, subject to the following conditions:
//
// The above copyright notice and this permission notice shall be included in all
// copies or substantial portions of the Software.
//
// THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
// IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
// FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
// AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
// LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
// OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
// SOFTWARE.

#include "pdfsendmail.h"

#include <QDir>
#include <QWidget>
#include <QFileInfo>

#include <array>
#include <vector>

#include "pdfdbgheap.h"

#ifdef Q_OS_WIN
#include <Windows.h>
#include <MAPI.h>
#include <string>
#endif

namespace pdfviewer
{

bool PDFSendMail::sendMail(QWidget* parent, QString subject, QString fileName)
{
    return sendMail(parent, std::move(subject), QStringList(fileName), QString());
}

bool PDFSendMail::sendMail(QWidget* parent, QString subject, QStringList fileNames, QString text)
{
#ifdef Q_OS_WIN

#if !defined(PDF4QT_COMPILER_MINGW)
    std::wstring subjectString = subject.toStdWString();
    std::wstring textString = text.replace(QStringLiteral("\r\n"), QStringLiteral("\n")).replace(QLatin1Char('\n'), QStringLiteral("\r\n")).toStdWString();

    // Names and paths of the attached files (the strings must live until the message is sent)
    std::vector<std::wstring> fileNameStrings;
    std::vector<std::wstring> filePathStrings;
    for (const QString& fileName : fileNames)
    {
        QFileInfo fileInfo(fileName);
        fileNameStrings.push_back(fileInfo.fileName().toStdWString());
        filePathStrings.push_back(QDir::toNativeSeparators(fileInfo.absoluteFilePath()).toStdWString());
    }

    std::array<wchar_t, MAX_PATH> systemDirectoryBuffer = { };
    if (!::GetSystemDirectoryW(systemDirectoryBuffer.data(), uint(systemDirectoryBuffer.size())))
    {
        return false;
    }

    QString systemDirectory = QString::fromWCharArray(systemDirectoryBuffer.data());
    QString mapiDllPath = QString("%1\\MAPI32.dll").arg(systemDirectory);
    QFileInfo mapiDllPathInfo(mapiDllPath);
    QString mapiDllPathCorrected = mapiDllPathInfo.absoluteFilePath();

    std::vector<wchar_t> mapiDllPathWchar(mapiDllPathCorrected.size() + 1);
    qsizetype length = mapiDllPathCorrected.toWCharArray(mapiDllPathWchar.data());
    mapiDllPathWchar[length] = 0;

    HMODULE mapiLib = ::LoadLibraryW(mapiDllPathWchar.data());
    if (!mapiLib)
    {
        return false;
    }

    LPMAPISENDMAILW SendMail;
    SendMail = (LPMAPISENDMAILW)GetProcAddress(mapiLib, "MAPISendMailW");
    if (!SendMail)
    {
        ::FreeLibrary(mapiLib);
        return false;
    }

    // Jakub Melka: now, we have function for mail sending, we can use it!
    // First, we must fill the info structures.
    std::vector<MapiFileDescW> fileDescs(fileNameStrings.size());
    for (size_t i = 0; i < fileDescs.size(); ++i)
    {
        MapiFileDescW& fileDesc = fileDescs[i];
        ::ZeroMemory(&fileDesc, sizeof(fileDesc));

        fileDesc.nPosition = ULONG(-1);
        fileDesc.lpszFileName = const_cast<PWSTR>(fileNameStrings[i].c_str());
        fileDesc.lpszPathName = const_cast<PWSTR>(filePathStrings[i].c_str());
    }

    MapiMessageW message;
    ::ZeroMemory(&message, sizeof(message));

    message.lpszSubject = const_cast<PWSTR>(subjectString.c_str());
    if (!textString.empty())
    {
        message.lpszNoteText = const_cast<PWSTR>(textString.c_str());
    }
    message.nFileCount = ULONG(fileDescs.size());
    message.lpFiles = fileDescs.empty() ? nullptr : fileDescs.data();

    const int returnCode = SendMail(0, parent->winId(), &message, MAPI_LOGON_UI | MAPI_DIALOG, 0);

    ::FreeLibrary(mapiLib);

    switch (returnCode)
    {
        case SUCCESS_SUCCESS:
        case MAPI_USER_ABORT:
        case MAPI_E_LOGIN_FAILURE:
            return true;

        default:
            return false;
    }
#endif

    return false;
#elif defined(Q_OS_UNIX)
    // TODO
    Q_UNUSED(parent);
    Q_UNUSED(subject);
    Q_UNUSED(fileNames);
    Q_UNUSED(text);
    return false;
#else
    static_assert(false, "Implement this for another OS!");
    return false;
#endif
}

}   // namespace pdfviewer
