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

#ifndef PDFSENDMAIL_H
#define PDFSENDMAIL_H

#include <QString>
#include <QStringList>

class QWidget;

namespace pdfviewer
{

class PDFSendMail
{
public:
    PDFSendMail() = delete;

    static bool sendMail(QWidget* parent, QString subject, QString fileName);

    /// Opens a new message of the mail program of the user with the files attached
    /// and the text of the message (the user adds the recipients and sends it).
    /// Returns false, if the computer has no mail program reached this way.
    static bool sendMail(QWidget* parent, QString subject, QStringList fileNames, QString text);
};

}   // namespace pdfviewer

#endif // PDFSENDMAIL_H
