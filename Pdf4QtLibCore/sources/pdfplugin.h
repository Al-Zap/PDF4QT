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

#ifndef PDFPLUGIN_H
#define PDFPLUGIN_H

#include "pdfdocument.h"
#include "pdftextlayout.h"
#include "pdfassistant.h"

#include <QObject>
#include <QJsonObject>
#include <QPointF>

#include <vector>

class QAction;
class QMainWindow;

namespace pdf
{
class PDFWidget;
class PDFCMSManager;

struct PDF4QTLIBCORESHARED_EXPORT PDFPluginInfo
{
    QString name;
    QString author;
    QString version;
    QString license;
    QString description;
    QString pluginFile;
    QString pluginFileWithPath;

    static PDFPluginInfo loadFromJson(const QJsonObject* json);
};
using PDFPluginInfos = std::vector<PDFPluginInfo>;

class IPluginDataExchange
{
public:
    explicit IPluginDataExchange() = default;
    virtual ~IPluginDataExchange() = default;

    struct VoiceSettings
    {
        QString directory;
        QString voiceName;
        double volume = 1.0;
        double rate = 0.0;
        double pitch = 0.0;
    };

    virtual QString getOriginalFileName() const = 0;
    virtual pdf::PDFTextSelection getSelectedText() const = 0;
    virtual QMainWindow* getMainWindow() const = 0;
    virtual VoiceSettings getVoiceSettings() const = 0;

    /// Opens the document in the application (in a new tab of the editor).
    /// Returns false, if the application can't open documents for the plugins.
    virtual bool openDocumentFromPlugin(const QString& fileName) { Q_UNUSED(fileName); return false; }

    /// Checks the file, into which a plugin writes a new document: the open document and
    /// documents with unsaved changes are not overwritten, the user is told why.
    /// \param fileName File name
    /// \param isReplaceConfirmed The user has already confirmed replacing of an existing file
    /// \param parent Parent of the message
    virtual bool checkOutputFileOfPlugin(const QString& fileName, bool isReplaceConfirmed, QWidget* parent) { Q_UNUSED(fileName); Q_UNUSED(isReplaceConfirmed); Q_UNUSED(parent); return true; }
};

class PDF4QTLIBCORESHARED_EXPORT PDFPlugin : public QObject
{
    Q_OBJECT

public:
    explicit PDFPlugin(QObject* parent);

    /// Menu of the main window, in which the menu of the plugin is created.
    enum class PluginMenuLocation
    {
        Tools,  ///< Menu of the plugin is a submenu of the Tools menu
        Edit    ///< Menu of the plugin is a submenu of the Edit menu
    };

    virtual void setDataExchangeInterface(IPluginDataExchange* dataExchangeInterface);
    virtual void setWidget(PDFWidget* widget);
    virtual void setCMSManager(PDFCMSManager* manager);
    virtual void setDocument(const PDFModifiedDocument& document);
    virtual std::vector<QAction*> getActions() const;
    virtual QString getPluginMenuName() const = 0;

    /// Returns the actions, which are placed on the toolbar of the plugin. All the
    /// actions of the plugin are placed there by default. A plugin with many actions
    /// can return only the most important ones, so the toolbar does not take too much
    /// space of the window. The returned actions must be a subset of the actions
    /// returned by the getActions function.
    virtual std::vector<QAction*> getToolbarActions() const;

    /// Returns the menu of the main window, in which the menu of the plugin is created.
    /// Plugins which modify the document are expected to be placed in the Edit menu,
    /// the other ones in the Tools menu.
    virtual PluginMenuLocation getPluginMenuLocation() const;

    /// Returns the area of the user interface, where the plugin belongs ("view",
    /// "measure", "lighting", "forms", "organize", "markup"). The ribbon of the editor
    /// places the actions of the known plugins into the groups of its tabs, other
    /// plugins get a group of their own on the Advanced tab. An empty string (the
    /// default) means the plugin is an advanced one. The classic layout ignores it.
    virtual QString getToolbarSection() const;

    /// Returns true, if the plugin holds changes, which were not written into
    /// the document yet (for example the edited page content, which is written
    /// into the document when the page content editing is finished). Such changes
    /// are not a part of the saved document, so the user is asked before saving,
    /// if the changes should be written into the document.
    virtual bool hasUnwrittenChanges() const;

    /// Writes the changes held by the plugin into the document. It is called
    /// before the document is saved, when the user confirms it.
    /// \returns False, if the changes were not written into the document
    virtual bool writeUnwrittenChanges();

    /// Returns the measure dictionary of the scale of the drawing at the point of the page,
    /// or a null object, if the plugin does not know the scale (or it is not a measuring
    /// plugin). Measurements placed by the application get it (tool chest).
    /// \param pageIndex Page index
    /// \param point Point in the default user space of the page
    virtual PDFObject getMeasureAt(PDFInteger pageIndex, QPointF point) const;

    /// Returns the tools, which the AI assistant can use (they must only read
    /// the document, the context of the tools holds its own copy of it)
    virtual PDFAssistantTools getAssistantTools() const;

    /// Returns the tools, which an AI agent connected to the editor (agent connection,
    /// \ref PDFAgentServer) can use in addition to the tools of the assistant. These
    /// tools can change the document of the plugin (count markers, measurements),
    /// such tools run in the main thread (\p PDFAssistantTool::mainThread) and each
    /// change is a single step of the undo history.
    virtual PDFAssistantTools getAgentTools();

protected:
    IPluginDataExchange* m_dataExchangeInterface;
    PDFWidget* m_widget;
    PDFCMSManager* m_cmsManager;
    PDFDocument* m_document;
};

}   // namespace pdf

#endif // PDFPLUGIN_H
