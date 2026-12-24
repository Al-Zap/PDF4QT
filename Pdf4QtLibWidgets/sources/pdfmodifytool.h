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


#ifndef PDFMODIFYTOOL_H
#define PDFMODIFYTOOL_H

#include "pdfwidgettool.h"
#include "pdflengthentry.h"

#include <QTransform>

namespace pdf
{
class PDFWidgetAnnotationManager;

/// Modify commands of the drafting tools, as a CAD application has them: Move,
/// Copy, Rotate, Mirror and Scale of the selected markups by a base point. The
/// markups are selected before the command, or - when nothing is selected - the
/// command asks for them first (click, drag a window to the right or a crossing
/// to the left, Enter confirms). Then the user picks the base point and the
/// second point; the points snap to the drawing and to the markups and follow
/// the ortho mode and the polar tracking. Instead of the second point the user
/// can type the distance (120', Tab for the angle), the angle of the rotation
/// or the scale factor, and press Enter. A preview follows the cursor. Each
/// command is one undo step.
///
///  - Move: base point, second point.
///  - Copy: base point, then a copy for each second point, Enter or Esc ends.
///  - Rotate: center, then the direction (the angle is measured counterclockwise
///    on the screen from the direction to the right) or a typed angle.
///  - Mirror: two points of the mirror line. A mirrored copy is created,
///    Ctrl + click of the second point mirrors the markups themselves.
///  - Scale: base point, then a typed factor, or a reference point and the
///    point of the new size (the factor is the ratio of the distances).
class PDF4QTLIBWIDGETSSHARED_EXPORT PDFModifyTool : public PDFWidgetTool
{
    Q_OBJECT

private:
    using BaseClass = PDFWidgetTool;

public:
    enum class Operation
    {
        Move,
        Copy,
        Rotate,
        Mirror,
        Scale
    };

    enum class Stage
    {
        Inactive,
        SelectMarkups,      ///< Nothing was selected, the user selects the markups
        BasePoint,          ///< The base point is being picked
        ReferencePoint,     ///< Reference point of the scale is being picked
        TargetPoint         ///< The second point is being picked
    };

    explicit PDFModifyTool(PDFDrawWidgetProxy* proxy, Operation operation, QAction* action, QObject* parent);

    Operation getOperation() const { return m_operation; }
    Stage getStage() const { return m_stage; }

    /// Returns the name of the command ("Move", ...)
    QString getOperationName() const;

    /// Sets the function, which returns the scale of the sheet at a place. It is
    /// used for the distance typed in Move and Copy.
    void setLengthScaleProvider(PDFLengthEntry::ScaleProvider scaleProvider) { m_lengthEntry.setScaleProvider(std::move(scaleProvider)); }

    /// Returns the text typed by the user (distance of Move and Copy, angle
    /// of Rotate, factor of Scale)
    QString getTypedText() const;

    /// Returns the transformation (in the page coordinates) moving the base point to the target point
    static QTransform createTranslation(const QPointF& basePoint, const QPointF& targetPoint);

    /// Returns the rotation (in the page coordinates) around the base point. The
    /// positive angle rotates counterclockwise, as the user sees the page.
    static QTransform createRotation(const QPointF& basePoint, PDFReal angleDegrees);

    /// Returns the transformation (in the page coordinates) mirroring by the line
    /// given by two points. Returns identity, if the points are the same.
    static QTransform createMirror(const QPointF& firstPoint, const QPointF& secondPoint);

    /// Returns the uniform scaling (in the page coordinates) from the base point
    static QTransform createScaling(const QPointF& basePoint, PDFReal factor);

    /// Returns the angle (in degrees, counterclockwise on the screen from the direction
    /// to the right, in the range (-180, 180]) of the direction from the base point
    /// to the point
    /// \param basePoint Base point in the page coordinates
    /// \param point Point in the page coordinates
    /// \param rotation Rotation of the page on the screen
    static PDFReal getScreenAngle(const QPointF& basePoint, const QPointF& point, PageRotation rotation);

    virtual void drawPostRendering(QPainter* painter, QRect rect) const override;
    virtual void shortcutOverrideEvent(QWidget* widget, QKeyEvent* event) override;
    virtual void keyPressEvent(QWidget* widget, QKeyEvent* event) override;
    virtual void mousePressEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void mouseDoubleClickEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void mouseReleaseEvent(QWidget* widget, QMouseEvent* event) override;
    virtual void mouseMoveEvent(QWidget* widget, QMouseEvent* event) override;
    virtual bool cancelPendingInput() override;

protected:
    virtual void setActiveImpl(bool active) override;

private:
    void onPointPicked(PDFInteger pageIndex, QPointF pagePoint);

    PDFWidgetAnnotationManager* getAnnotationManager() const;

    /// Changes the stage (the pick tool is used only in the stages picking a point)
    void setStage(Stage stage);

    /// Shows the help of the stage in the status bar
    void showStageHelp();

    /// The user confirmed the selected markups
    void confirmSelection();

    /// Enter was pressed with a typed text
    void commitTypedText();

    /// Applies the transformation to the selected markups of the page of the
    /// base point and finishes the command (Copy continues with the next copy)
    /// \param transform Transformation in the page coordinates
    /// \param isCopy Transform copies of the markups
    void apply(const QTransform& transform, bool isCopy);

    /// Stops the tool later (the event, which finished the command, is still being processed)
    void finishLater();

    /// Returns the transformation for the second point at the given place, or
    /// nothing, when the command can't be done with it (a point at the base point...)
    std::optional<QTransform> getTransform(const QPointF& pagePoint) const;

    /// Returns the transformation of the preview (by the typed text or by the cursor)
    std::optional<QTransform> getPreviewTransform() const;

    /// Returns the second point of Move and Copy given by the typed distance
    std::optional<QPointF> getTypedTargetPoint() const;

    /// Returns the typed number (angle of Rotate, factor of Scale)
    std::optional<PDFReal> getTypedValue() const;

    /// Returns the rotation of the page of the base point on the screen
    PageRotation getScreenRotation() const;

    /// Returns true, if the key is a character of a typed number
    bool isValueKey(const QKeyEvent* event) const;

    /// Returns true, if the command takes a typed distance in the current stage
    bool isLengthEntryUsed() const;

    /// Returns true, if the command takes a typed number in the current stage
    bool isValueEntryUsed() const;

    /// Returns the text of the label drawn next to the cursor
    QString getCursorLabel() const;

    Operation m_operation;
    Stage m_stage = Stage::Inactive;
    PDFPickTool* m_pickTool;
    bool m_isPickToolUsed = false;
    bool m_isSelectionModeSet = false;
    PDFInteger m_pageIndex = -1;
    QPointF m_basePoint;
    QPointF m_referencePoint;
    PDFLengthEntry m_lengthEntry;
    QString m_valueText;
    int m_copyCount = 0;
};

}   // namespace pdf

#endif // PDFMODIFYTOOL_H
