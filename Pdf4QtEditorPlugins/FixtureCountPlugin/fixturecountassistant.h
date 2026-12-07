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

#ifndef FIXTURECOUNTASSISTANT_H
#define FIXTURECOUNTASSISTANT_H

#include "pdfassistant.h"

namespace pdfplugin
{

/// Tools of the AI assistant provided by the lighting plugin: fixture count of
/// the markers, statistics of the calculation points, tables read from the
/// sheets (luminaire schedules, statistics tables) and the lighting code check.
/// The tools only read the document.
class FixtureCountAssistantTools
{
public:
    FixtureCountAssistantTools() = delete;

    static pdf::PDFAssistantTools createTools();

    static pdf::PDFAssistantToolResult getFixtureCounts(pdf::PDFAssistantToolContext& context, const QJsonObject& input);
    static pdf::PDFAssistantToolResult readCalculationPoints(pdf::PDFAssistantToolContext& context, const QJsonObject& input);
    static pdf::PDFAssistantToolResult readTable(pdf::PDFAssistantToolContext& context, const QJsonObject& input);
    static pdf::PDFAssistantToolResult checkLightingCode(pdf::PDFAssistantToolContext& context, const QJsonObject& input);
};

}   // namespace pdfplugin

#endif // FIXTURECOUNTASSISTANT_H
