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

#ifndef MULTIPLYCONTROLLER_H
#define MULTIPLYCONTROLLER_H

#include "multiplydialog.h"

#include "pdfdocument.h"
#include "pdfdocumentdrawinterface.h"
#include "pdfpage.h"

#include <QObject>
#include <QPointer>

#include <functional>

class QAction;

namespace pdf
{
class PDFWidget;
}

namespace pdfplugin
{
class MultiplyTool;

/// Multiply: copies of the selected markups at a set spacing along a line
/// (drawn by the user or a selected line markup), or in rows and columns.
/// Distances are entered as real distances, they are converted to the page
/// by the scale of the sheet at the place of the copies.
class MultiplyController : public QObject, public pdf::IDocumentDrawInterface
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    /// Scale at a place of a sheet
    struct ScaleInfo
    {
        /// Real length (in the unit of the measurements) of one unit of the page
        pdf::PDFReal realPerPageUnit = 0.0;

        /// Unit of the real lengths ("ft")
        QString unitSymbol;

        /// Description of the scale shown in the dialog ("1 in = 40 ft")
        QString scaleText;
    };

    using ScaleFunction = std::function<ScaleInfo(pdf::PDFInteger pageIndex, const QPointF& point)>;

    explicit MultiplyController(pdf::PDFWidget* widget, ScaleFunction scaleFunction, QObject* parent);
    virtual ~MultiplyController() override;

    /// Action, which starts Multiply with the selected markups
    QAction* getAction() const { return m_action; }

    MultiplyTool* getTool() const { return m_tool; }

    void setDocument(const pdf::PDFModifiedDocument& document);
    void setSnapToDrawing(bool snapToDrawing);

    /// Starts Multiply with the markups selected in the widget (opens the dialog)
    void multiplySelection();

    virtual void drawPage(QPainter* painter,
                          pdf::PDFInteger pageIndex,
                          const pdf::PDFPrecompiledPage* compiledPage,
                          pdf::PDFTextLayoutGetter& layoutGetter,
                          const QTransform& pagePointToDevicePointMatrix,
                          const pdf::PDFColorConvertor& convertor,
                          QList<pdf::PDFRenderError>& errors) const override;

    /// Markups, which are multiplied
    struct Selection
    {
        pdf::PDFInteger pageIndex = -1;
        std::vector<pdf::PDFObjectReference> markups;   ///< Markups to be copied
        pdf::PDFObjectReference pathAnnotation;         ///< Selected line or polyline, along which the copies are placed
        QPolygonF path;                                 ///< Points of the selected line or polyline
        QRectF rectangle;                               ///< Bounding rectangle of the markups

        bool isValid() const { return pageIndex >= 0 && !markups.empty() && rectangle.isValid(); }
    };

    /// Returns the markups to be multiplied, determined from the selected annotations.
    /// A single line or polyline among other markups is the path of the copies.
    /// \param document Document
    /// \param annotations Selected annotations
    /// \param[out] errorMessage Reason, why the selection cannot be multiplied
    static Selection createSelection(const pdf::PDFDocument* document, const std::vector<pdf::PDFObjectReference>& annotations, QString* errorMessage);

    /// Result of the settings - shifts of the copies from the original markups
    struct Plan
    {
        std::vector<QPointF> offsets;   ///< Shift of each copy of the markups
        QString summary;                ///< Description of the copies for the user
    };

    /// Returns the copies along the path
    /// \param path Path (page coordinates)
    /// \param anchor Center of the markups
    /// \param settings Settings
    /// \param scale Scale at the start of the path
    static Plan planPath(const QPolygonF& path, const QPointF& anchor, const MultiplySettings& settings, const ScaleInfo& scale);

    /// Returns the copies in rows and columns
    /// \param right Unit vector in the page coordinates pointing to the right on the screen
    /// \param down Unit vector in the page coordinates pointing down on the screen
    /// \param settings Settings
    /// \param scale Scale at the markups
    static Plan planGrid(const QPointF& right, const QPointF& down, const MultiplySettings& settings, const ScaleInfo& scale);

    /// Returns the unit vectors of the page pointing to the right and down
    /// on the screen, when the page is displayed with the rotation
    /// \param rotation Combined rotation of the page and of the view
    /// \param[out] right Direction to the right
    /// \param[out] down Direction down
    static void getScreenDirections(pdf::PageRotation rotation, QPointF* right, QPointF* down);

private:
    void updateAction();
    void onPathFinished(pdf::PDFInteger pageIndex, QPolygonF path);
    void cancelPreview();
    Plan createPlan(const Selection& selection, const MultiplySettings& settings, const QPolygonF& path) const;

    /// Creates the copies in a single modification of the document (one undo step)
    bool createCopies(const Selection& selection, const std::vector<QPointF>& offsets);

    void showStatusMessage(const QString& text);

    QPointer<pdf::PDFWidget> m_widget;
    ScaleFunction m_scaleFunction;
    QAction* m_action;
    MultiplyTool* m_tool;
    const pdf::PDFDocument* m_document = nullptr;

    /// Markups being multiplied (while the dialog is open or the line is drawn)
    Selection m_selection;
    MultiplySettings m_settings;

    /// Copies previewed while the dialog is open (centers of the copies)
    std::vector<QPointF> m_previewPositions;
};

}   // namespace pdfplugin

#endif // MULTIPLYCONTROLLER_H
