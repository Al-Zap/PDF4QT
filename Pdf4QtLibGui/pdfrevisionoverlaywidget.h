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

#ifndef PDFREVISIONOVERLAYWIDGET_H
#define PDFREVISIONOVERLAYWIDGET_H

#include "pdfviewerglobal.h"
#include "pdfdocument.h"
#include "pdfdocumentdrawinterface.h"
#include "pdfrevisionoverlay.h"

#include <QWidget>

#include <functional>
#include <map>
#include <memory>

class QLabel;
class QSlider;
class QSpinBox;
class QCheckBox;
class QComboBox;
class QToolButton;

namespace pdf
{
class PDFWidget;
class PDFDrawWidgetProxy;
}

namespace pdfviewer
{

/// Live overlay of another revision of the document in the page view (Bluebeam
/// calls it Overlay Pages). The widget is the bar of the overlay (file, old page,
/// colors, opacity, alignment, state) and it draws the overlay into the pages of the
/// view: the ink of the old revision is drawn in the old color and multiplied with
/// the page, whose ink is tinted by the new color. Ink in both revisions is dark,
/// ink of a single revision has its color. The old page is paired with the shown page
/// by the page labels (sheet numbers) and aligned by the shift search of the visual
/// comparison in a worker thread, the image of the old page is rendered at the
/// resolution of the zoom in a worker thread too.
class PDF4QTLIBGUILIBSHARED_EXPORT PDFRevisionOverlayWidget : public QWidget, public pdf::IDocumentDrawInterface
{
    Q_OBJECT

private:
    using BaseClass = QWidget;

public:
    explicit PDFRevisionOverlayWidget(pdf::PDFWidget* pdfWidget, QWidget* parent);
    virtual ~PDFRevisionOverlayWidget() override;

    /// Sets the document shown in the view (the new revision). The alignments are kept,
    /// if only the annotations or the form fields have been changed.
    void setDocument(const pdf::PDFModifiedDocument& document);

    /// Sets the file name of the document shown in the view (the directory of the open dialog)
    void setDocumentFileName(const QString& fileName) { m_documentFileName = fileName; }

    /// Opens the old revision from the file. Returns true, if the file has been opened,
    /// otherwise the error message is returned in \p errorMessage (empty, if the user
    /// cancelled the password dialog).
    bool openFile(const QString& fileName, QString* errorMessage);

    /// Sets the old revision directly
    void setOldDocument(pdf::PDFDocumentPointer document, const QString& fileName);

    /// Lets the user choose the file of the old revision. Returns true, if a file has been opened.
    bool chooseFile();

    /// Returns true, if an old revision is loaded
    bool hasOldDocument() const { return !m_oldDocument.isNull(); }
    QString getOldFileName() const { return m_oldFileName; }

    /// Turns the drawing of the overlay on or off (the old revision stays loaded,
    /// so the overlay can be turned on again at once)
    void setOverlayActive(bool active);
    bool isOverlayActive() const { return m_active; }

    void setOldColor(QColor color);
    void setNewColor(QColor color);
    void setOpacity(pdf::PDFReal opacity);
    void setNewRevisionColored(bool colored);
    void setAlignment(pdf::PDFVisualCompareSettings::Alignment alignment);
    QColor getOldColor() const { return m_settings.oldColor; }
    QColor getNewColor() const { return m_settings.newColor; }
    pdf::PDFReal getOpacity() const { return m_opacity; }
    bool isNewRevisionColored() const { return m_newRevisionColored; }
    pdf::PDFVisualCompareSettings::Alignment getAlignment() const { return m_settings.alignment; }

    /// Sets the old page shown over the new page, -1 means the automatic choice
    /// (the same page label, otherwise the same page number)
    void setOldPage(pdf::PDFInteger newPageIndex, pdf::PDFInteger oldPageIndex);

    /// State of the overlay of a page of the view
    struct PageState
    {
        pdf::PDFInteger oldPageIndex = -1;  ///< Old page shown over the page (-1 = none)
        bool aligned = false;               ///< The old page has been aligned
        bool pending = false;               ///< Alignment or rendering is running
        QPointF shiftMM;                    ///< Shift of the old page in millimeters
        pdf::PDFReal resolution = 0.0;      ///< Resolution of the image of the old page
        QString errorMessage;               ///< Error of the alignment
    };

    /// Returns the state of the page, the page is not aligned by this call
    PageState getPageState(pdf::PDFInteger newPageIndex) const;

    /// Starts the alignment of the page, if it has not been started yet (the view starts
    /// it when the page is drawn)
    void requestPage(pdf::PDFInteger newPageIndex);

    /// Text of the state of the overlay for the current page
    QString getStatusText() const;

    virtual void drawPage(QPainter* painter,
                          pdf::PDFInteger pageIndex,
                          const pdf::PDFPrecompiledPage* compiledPage,
                          pdf::PDFTextLayoutGetter& layoutGetter,
                          const QTransform& pagePointToDevicePointMatrix,
                          const pdf::PDFColorConvertor& convertor,
                          QList<pdf::PDFRenderError>& errors) const override;

    /// The overlay is drawn under the annotations
    virtual int getDrawPriority() const override;

    /// Largest number of pixels of an image of the old page
    static constexpr qint64 MAXIMAL_IMAGE_PIXELS = 24000000;

    /// Largest memory used by the images of the old pages in bytes
    static constexpr qint64 MAXIMAL_IMAGE_MEMORY = 384LL * 1024 * 1024;

signals:
    void closeRequested();
    void overlayChanged();

private:
    struct PageEntry
    {
        pdf::PDFInteger oldPageIndex = -1;
        bool alignmentPending = false;
        bool aligned = false;
        QString errorMessage;
        QTransform oldPageToNewPage;
        QPointF shiftMM;

        bool renderPending = false;
        QImage inkImage;
        QImage tintedImage;
        QImage alphaImage;
        bool tintedForDarkPaper = false;
        QTransform imageToOldPage;
        pdf::PDFReal resolution = 0.0;
        quint64 lastUse = 0;

        qint64 getMemory() const { return inkImage.sizeInBytes() + tintedImage.sizeInBytes() + alphaImage.sizeInBytes(); }
    };

    struct JobResult
    {
        quint64 generation = 0;
        pdf::PDFInteger newPageIndex = -1;
        bool isAlignment = false;
        pdf::PDFRevisionOverlay::Alignment alignment;
        QImage inkImage;
        QTransform imageToOldPage;
        pdf::PDFReal resolution = 0.0;
        QString errorMessage;
    };

    void loadSettings();
    void saveSettings() const;
    void updateUi();
    void updateColorButton(QToolButton* button, QColor color);
    void onCurrentPageChanged();
    void onOldPageSpinBoxChanged(int value);
    void onJobFinished(const JobResult& result);
    void resetPages(bool clearOldPages);
    void recreateOverlay();
    void requestRepaint();
    void releaseImages(pdf::PDFInteger keptPageIndex);
    pdf::PDFInteger getCurrentPageIndex() const;

    PageEntry& getEntry(pdf::PDFInteger newPageIndex) const;
    void startAlignment(pdf::PDFInteger newPageIndex, PageEntry& entry) const;
    void startRendering(pdf::PDFInteger newPageIndex, PageEntry& entry, pdf::PDFReal resolution) const;
    void startJob(std::function<JobResult(void)> job) const;

    pdf::PDFWidget* m_pdfWidget;
    pdf::PDFDrawWidgetProxy* m_proxy;

    QLabel* m_titleLabel;
    QToolButton* m_openButton;
    QSpinBox* m_oldPageSpinBox;
    QToolButton* m_oldColorButton;
    QToolButton* m_newColorButton;
    QCheckBox* m_newRevisionColoredCheckBox;
    QSlider* m_opacitySlider;
    QComboBox* m_alignmentComboBox;
    QLabel* m_statusLabel;
    QToolButton* m_closeButton;

    pdf::PDFDocumentPointer m_oldDocument;
    pdf::PDFDocumentPointer m_newDocument;
    QString m_oldFileName;
    QString m_documentFileName;
    std::vector<QString> m_oldLabels;
    std::vector<QString> m_newLabels;
    std::shared_ptr<pdf::PDFRevisionOverlay> m_overlay;

    pdf::PDFRevisionOverlaySettings m_settings;
    pdf::PDFReal m_opacity = 1.0;
    bool m_newRevisionColored = true;
    bool m_active = false;
    bool m_updatingUi = false;

    std::map<pdf::PDFInteger, pdf::PDFInteger> m_oldPageOverrides;
    mutable std::map<pdf::PDFInteger, PageEntry> m_pages;
    mutable quint64 m_useCounter = 0;
    quint64 m_generation = 0;
};

}   // namespace pdfviewer

#endif // PDFREVISIONOVERLAYWIDGET_H
