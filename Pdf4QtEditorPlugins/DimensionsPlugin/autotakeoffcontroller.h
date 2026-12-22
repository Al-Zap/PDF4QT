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

#ifndef AUTOTAKEOFFCONTROLLER_H
#define AUTOTAKEOFFCONTROLLER_H

#include "pdfautotakeoff.h"
#include "pdfdocument.h"
#include "pdfdocumentdrawinterface.h"
#include "pdftakeoffitems.h"

#include <QDialog>
#include <QObject>
#include <QPainterPath>
#include <QPointer>
#include <QPolygonF>

#include <functional>
#include <map>

class QAction;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTreeWidget;
class QTreeWidgetItem;

namespace pdf
{
class PDFWidget;
}

namespace pdfplugin
{
class AutoTakeoffController;

/// Review of the proposals of the automatic takeoff. The proposals of the sheet
/// (or of all sheets) are listed by the way they are drawn (layer, color, line
/// width, dashes, hatch), each of them with its runs or areas. The user checks
/// the proposals and the pieces to keep, picks a takeoff item for each proposal
/// (or a new item of the suggested name), and creates measured markups of the
/// checked pieces. The selected row is shown on the sheet. The dialog is not
/// modal, so the sheet can be zoomed and panned while reviewing. Pieces, which
/// would be taken twice, are listed, but not checked: the second line of a double
/// line (two faces of a curb), and pieces measured by a markup already (created
/// by an earlier pass).
class AutoTakeoffDialog : public QDialog
{
    Q_OBJECT

private:
    using BaseClass = QDialog;

public:
    explicit AutoTakeoffDialog(AutoTakeoffController* controller, QWidget* parent);
    virtual ~AutoTakeoffDialog() override;

    /// Columns of the list of the proposals
    enum Column
    {
        ProposalColumn,
        SheetColumn,
        CountColumn,
        QuantityColumn,
        ItemColumn,
        ColumnCount
    };

    /// Finds the proposals of the sheet or of all sheets (by the settings of the dialog)
    void find();

    /// Shows the proposals
    void setProposals(pdf::PDFAutoTakeoffProposals proposals);

    /// Creates the markups of the checked pieces. Returns the count of the created markups.
    int createMarkups();

    const pdf::PDFAutoTakeoffProposals& getProposals() const { return m_proposals; }

    QTreeWidget* getTreeWidget() const { return m_treeWidget; }
    QComboBox* getScopeComboBox() const { return m_scopeComboBox; }
    QCheckBox* getRunsCheckBox() const { return m_runsCheckBox; }
    QCheckBox* getAreasCheckBox() const { return m_areasCheckBox; }
    QDoubleSpinBox* getMinimalLengthSpinBox() const { return m_minimalLengthSpinBox; }
    QDoubleSpinBox* getMinimalAreaSpinBox() const { return m_minimalAreaSpinBox; }
    QComboBox* getItemComboBox() const { return m_itemComboBox; }
    QLineEdit* getNewItemNameEdit() const { return m_newItemNameEdit; }
    QPushButton* getFindButton() const { return m_findButton; }
    QPushButton* getCreateButton() const { return m_createButton; }
    QLabel* getSummaryLabel() const { return m_summaryLabel; }
    QLabel* getScaleLabel() const { return m_scaleLabel; }
    QLabel* getNoteLabel() const { return m_noteLabel; }

    /// Text of the quantity of a piece of a proposal in the units of the measurements
    QString getQuantityText(const pdf::PDFAutoTakeoffProposal& proposal, pdf::PDFReal value, const QPointF& point) const;

protected:
    virtual void closeEvent(QCloseEvent* event) override;

private:
    void updateItemEditor();
    void updateSummary();
    void updateHighlight();
    void updateItemText(QTreeWidgetItem* item);
    void onItemComboBoxChanged();
    void onNewItemNameEdited(const QString& text);
    void loadSettings();
    void saveSettings() const;

    /// Returns the top level rows of the selected rows (a selected piece gives its proposal)
    std::vector<QTreeWidgetItem*> getSelectedProposalItems() const;

    /// Real length or area of a piece in the units of the measurements
    pdf::PDFReal getRealValue(const pdf::PDFAutoTakeoffProposal& proposal, pdf::PDFReal value, const QPointF& point) const;

    AutoTakeoffController* m_controller;
    pdf::PDFAutoTakeoffProposals m_proposals;
    QComboBox* m_scopeComboBox;
    QCheckBox* m_runsCheckBox;
    QCheckBox* m_areasCheckBox;
    QDoubleSpinBox* m_minimalLengthSpinBox;
    QDoubleSpinBox* m_minimalAreaSpinBox;
    QPushButton* m_findButton;
    QLabel* m_scaleLabel;
    QLabel* m_noteLabel;
    QTreeWidget* m_treeWidget;
    QComboBox* m_itemComboBox;
    QLineEdit* m_newItemNameEdit;
    QLabel* m_summaryLabel;
    QPushButton* m_createButton;
    bool m_isUpdating = false;
};

/// Automatic first pass of the takeoff (Measure > Takeoff > Auto Takeoff): finds
/// runs (conduit, trench, curb, utility lines) and areas (paving, concrete, hatches)
/// of the drawing by its layers, colors, line widths, line types and hatches
/// (\p pdf::PDFAutoTakeoff), shows them for a review, and creates measured markups
/// of the accepted ones, which belong to takeoff items (one step of undo).
class AutoTakeoffController : public QObject, public pdf::IDocumentDrawInterface
{
    Q_OBJECT

private:
    using BaseClass = QObject;

public:
    /// Scale of a place of a sheet: real length (in the unit of the measurements)
    /// of one unit of the page, real area of one square unit of the page
    struct ScaleInfo
    {
        pdf::PDFReal realPerPageUnit = 1.0;
        pdf::PDFReal areaPerPageUnit = 1.0;
        QString lengthSymbol;
        QString areaSymbol;
        bool isCalibrated = false;
    };

    using ScaleFunction = std::function<ScaleInfo(pdf::PDFInteger pageIndex, const QPointF& point)>;

    /// A markup to create - a measured length of a run, or a measured area
    struct Markup
    {
        pdf::PDFInteger pageIndex = -1;
        bool isArea = false;
        std::vector<QPointF> points;                ///< Polyline (closed run: the first point repeated) or the outline of the area
        std::vector<std::vector<QPointF>> holes;    ///< Cutouts of an area
        QString itemId;                             ///< Takeoff item of the markup
    };

    /// Creates the markups in one modification of the document and assigns their
    /// takeoff items. Returns the created markups.
    using CreateFunction = std::function<std::vector<pdf::PDFObjectReference>(const std::vector<Markup>& markups, const pdf::PDFTakeoffItemLibrary& library)>;

    /// Returns the index of the sheet, which the user looks at
    using CurrentPageFunction = std::function<pdf::PDFInteger()>;

    explicit AutoTakeoffController(pdf::PDFWidget* widget,
                                   ScaleFunction scaleFunction,
                                   CreateFunction createFunction,
                                   CurrentPageFunction currentPageFunction,
                                   QObject* parent);
    virtual ~AutoTakeoffController() override;

    QAction* getAction() const { return m_action; }

    void setDocument(const pdf::PDFModifiedDocument& document);
    const pdf::PDFDocument* getDocument() const { return m_document; }

    /// Shows the review dialog (creates it when needed)
    AutoTakeoffDialog* showDialog();
    AutoTakeoffDialog* getDialog() const { return m_dialog; }

    /// Finds the proposals of the pages (in a long operation with a progress dialog)
    /// \param pages Pages
    /// \param minimalLength Shortest run in the units of the measurements
    /// \param minimalArea Smallest area in the units of the measurements
    /// \param findRuns Runs are found
    /// \param findAreas Areas are found
    /// \param[out] isCancelled The user cancelled the search
    pdf::PDFAutoTakeoffProposals findProposals(const std::vector<pdf::PDFInteger>& pages,
                                               pdf::PDFReal minimalLength,
                                               pdf::PDFReal minimalArea,
                                               bool findRuns,
                                               bool findAreas,
                                               bool* isCancelled = nullptr);

    /// Creates the markups (see \p CreateFunction)
    std::vector<pdf::PDFObjectReference> createMarkups(const std::vector<Markup>& markups, const pdf::PDFTakeoffItemLibrary& library);

    ScaleInfo getScale(pdf::PDFInteger pageIndex, const QPointF& point) const;
    pdf::PDFInteger getCurrentPageIndex() const;
    QStringList getSheetNames() const;

    /// Library of the takeoff items of the user
    pdf::PDFTakeoffItemLibrary& getLibrary() { return m_library; }
    void loadLibrary();
    bool saveLibrary();

    /// Takeoff item used last time for proposals drawn the same way (\p pdf::PDFAutoTakeoffProposal::getKey)
    static QString getRememberedItem(const QString& key);
    static void rememberItem(const QString& key, const QString& itemId);

    /// Highlighted geometry of the selected rows of the dialog
    struct Highlight
    {
        std::vector<QPolygonF> runs;        ///< Polylines (closed runs are closed polygons)
        std::vector<QPainterPath> areas;    ///< Areas with their holes
        bool isSelected = false;            ///< Selected rows are drawn stronger than the checked ones
    };

    /// Sets the highlighted pieces of the pages (checked and selected rows of the dialog)
    void setHighlight(std::map<pdf::PDFInteger, std::vector<Highlight>> highlight);

    /// Shows the rectangle of the page in the view
    void showRectangle(pdf::PDFInteger pageIndex, const QRectF& rectangle);

    void showStatusMessage(const QString& text);

    virtual void drawPage(QPainter* painter,
                          pdf::PDFInteger pageIndex,
                          const pdf::PDFPrecompiledPage* compiledPage,
                          pdf::PDFTextLayoutGetter& layoutGetter,
                          const QTransform& pagePointToDevicePointMatrix,
                          const pdf::PDFColorConvertor& convertor,
                          QList<pdf::PDFRenderError>& errors) const override;

    /// Tolerance of the simplification of the runs and the areas (page units)
    static constexpr pdf::PDFReal SIMPLIFY_TOLERANCE = 0.25;

private:
    void updateAction();

    QPointer<pdf::PDFWidget> m_widget;
    ScaleFunction m_scaleFunction;
    CreateFunction m_createFunction;
    CurrentPageFunction m_currentPageFunction;
    QAction* m_action;
    QPointer<AutoTakeoffDialog> m_dialog;
    const pdf::PDFDocument* m_document = nullptr;
    pdf::PDFTakeoffItemLibrary m_library;
    std::map<pdf::PDFInteger, std::vector<Highlight>> m_highlight;
};

}   // namespace pdfplugin

#endif // AUTOTAKEOFFCONTROLLER_H
