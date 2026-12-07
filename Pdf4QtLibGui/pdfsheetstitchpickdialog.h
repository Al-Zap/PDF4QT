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

#ifndef PDFSHEETSTITCHPICKDIALOG_H
#define PDFSHEETSTITCHPICKDIALOG_H

#include "pdfviewerglobal.h"
#include "pdfsheetstitch.h"

#include <QDialog>
#include <QGraphicsView>

#include <functional>
#include <optional>

class QLabel;
class QComboBox;
class QListWidget;
class QPushButton;
class QGraphicsPixmapItem;
class QGraphicsLineItem;

namespace pdfviewer
{

/// View of a sheet, in which a line is picked by a click. The view is zoomed by the mouse
/// wheel and moved by dragging, a click (press and release at the same place) picks a point.
class PDF4QTLIBGUILIBSHARED_EXPORT PDFSheetStitchPickView : public QGraphicsView
{
    Q_OBJECT

private:
    using BaseClass = QGraphicsView;

public:
    explicit PDFSheetStitchPickView(QWidget* parent);

    /// Shows the image of the page
    /// \param image Image of the page
    /// \param pageToImage Maps page coordinates to the pixels of the image
    void setPage(const QImage& image, const QTransform& pageToImage);

    /// Shows the picked line (page coordinates), or no line
    void setLine(const std::optional<QLineF>& line);

    /// Returns the size of a pixel of the view in page coordinates
    pdf::PDFReal getPixelSize() const;

    /// Zooms the view by the factor around the position in the viewport
    void zoom(pdf::PDFReal factor, QPoint position);

signals:
    /// The user has clicked at the point of the page (page coordinates)
    void pointPicked(QPointF pagePoint);

protected:
    virtual void wheelEvent(QWheelEvent* event) override;
    virtual void mousePressEvent(QMouseEvent* event) override;
    virtual void mouseReleaseEvent(QMouseEvent* event) override;
    virtual void resizeEvent(QResizeEvent* event) override;

private:
    QGraphicsPixmapItem* m_pixmapItem;
    QGraphicsLineItem* m_lineItem;
    QTransform m_pageToImage;
    QPoint m_pressPosition;
    bool m_isFitted;
};

/// Matchlines picked by the user (Stitch Sheets): a sheet is chosen on each side, the matchline is
/// clicked in each sheet (the line of the drawing under the click is taken, dashes are joined) and
/// the pair of the lines joins the sheets. Used for sheets without matchline notes or to correct
/// a matchline found from the notes.
class PDF4QTLIBGUILIBSHARED_EXPORT PDFSheetStitchPickDialog : public QDialog
{
    Q_OBJECT

public:
    /// Pages of the document
    struct Provider
    {
        /// Draws the page into an image of the given width, returns the matrix mapping the page coordinates to the image
        std::function<QImage(pdf::PDFInteger pageIndex, int width, QTransform* pageToImage)> renderPage;

        /// Finds the line of the drawing at the point (page coordinates) within the tolerance
        std::function<std::optional<QLineF>(pdf::PDFInteger pageIndex, QPointF point, pdf::PDFReal tolerance)> findLine;
    };

    /// \param sheetNames Names of the pages (one for each page)
    /// \param provider Pages of the document
    /// \param joins Joins picked before
    /// \param pageA Page shown on the left side
    /// \param pageB Page shown on the right side
    explicit PDFSheetStitchPickDialog(const QStringList& sheetNames,
                                      Provider provider,
                                      const std::vector<pdf::PDFSheetStitch::LineJoin>& joins,
                                      pdf::PDFInteger pageA,
                                      pdf::PDFInteger pageB,
                                      QWidget* parent);

    /// Returns the picked joins
    const std::vector<pdf::PDFSheetStitch::LineJoin>& getJoins() const { return m_joins; }

    /// Picks the line at the point of the page of the side (0 = left, 1 = right), as if the user clicked there
    void pickLine(int side, QPointF pagePoint);

    /// Returns the line picked on the side (0 = left, 1 = right)
    std::optional<QLineF> getPickedLine(int side) const { return m_sides[side].line; }

    /// Adds the join of the picked lines
    void addJoin();

private:
    struct Side
    {
        QComboBox* comboBox = nullptr;
        PDFSheetStitchPickView* view = nullptr;
        QLabel* label = nullptr;
        std::optional<QLineF> line;
    };

    void showPage(int side);
    void updateJoins();
    void updateButtons();
    pdf::PDFInteger getPage(int side) const;
    QString getSheetName(pdf::PDFInteger pageIndex) const;

    QStringList m_sheetNames;
    Provider m_provider;
    std::vector<pdf::PDFSheetStitch::LineJoin> m_joins;
    Side m_sides[2];
    QListWidget* m_joinsList;
    QPushButton* m_addButton;
    QPushButton* m_removeButton;
};

}   // namespace pdfviewer

#endif // PDFSHEETSTITCHPICKDIALOG_H
