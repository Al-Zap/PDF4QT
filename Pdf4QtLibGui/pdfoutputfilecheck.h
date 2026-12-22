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

#ifndef PDFOUTPUTFILECHECK_H
#define PDFOUTPUTFILECHECK_H

#include <QString>

#include <functional>

class QWidget;

namespace pdfviewer
{

/// Check of the file, into which a dialog writes a new document. Returns false, if the file
/// must not be written (it is open in the program with unsaved changes, or the user doesn't
/// want to replace it). Parameters are the file name, a flag that the user has already
/// confirmed the replacement of the file, and the parent of the message boxes.
using PDFOutputFileCheck = std::function<bool(const QString& fileName, bool isReplaceConfirmed, QWidget* parent)>;

}   // namespace pdfviewer

#endif // PDFOUTPUTFILECHECK_H
