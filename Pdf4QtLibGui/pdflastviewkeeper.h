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

#ifndef PDFLASTVIEWKEEPER_H
#define PDFLASTVIEWKEEPER_H

#include "pdfviewerglobal.h"
#include "pdfdrawspacecontroller.h"

#include <QObject>
#include <QPointer>

#include <optional>

namespace pdfviewer
{

/// Reopens the documents at the place where they were left: the sheet, the zoom
/// and the point of the sheet in the center of the view. The places are stored
/// in the settings under the path of the file, only the most recent ones are kept.
///
/// The view gets its final size often after the document is opened (a tab in the
/// background is not laid out until it is shown, panels appear with the document),
/// so the restored place is shown again after each change of the size of the view,
/// until the user goes somewhere else.
class PDF4QTLIBGUILIBSHARED_EXPORT PDFLastViewKeeper : public QObject
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    using ViewState = pdf::PDFDrawWidgetProxy::ViewState;
    using ViewPosition = pdf::PDFDrawWidgetProxy::ViewPosition;

    explicit PDFLastViewKeeper(pdf::PDFDrawWidgetProxy* proxy, QObject* parent);

    /// Number of the documents, whose places are remembered
    static constexpr int MAXIMUM_DOCUMENTS = 500;

    /// Shows the place where the document was left. The document must be set
    /// to the view. Nothing is done for a document opened for the first time.
    /// \param fileName File name of the document
    /// \returns true, if the document was opened before
    bool restoreView(const QString& fileName);

    /// Remembers the displayed place of the document
    /// \param fileName File name of the document
    void storeView(const QString& fileName);

    /// The restored place is not held anymore (another document, changed pages)
    void clear();

    /// Reads the remembered place of the document from the settings
    static std::optional<ViewState> readView(const QString& fileName);

    /// Writes the place of the document to the settings
    static void writeView(const QString& fileName, const ViewState& state);

    virtual bool eventFilter(QObject* watched, QEvent* event) override;

private:
    /// Shows the restored place and remembers the position of the view
    void showRestoredView();

    /// Returns true, if the view was not moved since the place was restored
    bool isRestoredViewShown() const;

    QPointer<pdf::PDFDrawWidgetProxy> m_proxy;
    ViewState m_restoredState;          ///< Place, which is held (invalid = none)
    ViewPosition m_restoredPosition;    ///< Position of the view at the restored place
    bool m_isShowingRestoredView = false;
    QString m_storedFileName;           ///< Last stored place (the settings are not written again)
    ViewState m_storedState;
};

}   // namespace pdfviewer

#endif // PDFLASTVIEWKEEPER_H
