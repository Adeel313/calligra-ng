/* This file is part of the KDE project
   SPDX-FileCopyrightText: 2006-2007 Thorsten Zachmann <zachmann@kde.org>
   SPDX-FileCopyrightText: 2008 Carlos Licea <carlos.licea@kdemail.org>
   SPDX-FileCopyrightText: 2009-2010 Benjamin Port <port.benjamin@gmail.com>
   SPDX-FileCopyrightText: 2009 Yannick Motta <yannick.motta@gmail.com>

   SPDX-License-Identifier: LGPL-2.0-or-later
*/
#include "KPrView.h"

#include <QActionGroup>
#include <QDockWidget>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QMenu>
#include <QPlainTextEdit>
#include <QScopedValueRollback>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStatusBar>
#include <QTextCursor>
#include <QTextDocument>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>
#include <QWidgetAction>
#include <QtMath>

#include <KActionCollection>
#include <KActionMenu>
#include <KLocalizedString>
#include <KSharedConfig>
#include <ktoggleaction.h>

#include <KoIcon.h>

#include <KoCanvasResourceManager.h>
#include <KoChartInterface.h>
#include <KoComponentData.h>
#include <KoDocumentInfo.h>
#include <KoMainWindow.h>
#include <KoPACanvasBase.h>
#include <KoPAViewModeNormal.h>
#include <KoRibbonIcons.h>
#include <KoRibbonLayout.h>
#include <KoSelection.h>
#include <KoShapeLayer.h>
#include <KoShapeManager.h>
#include <KoTextShapeDataBase.h>
#include <KoToolBase.h>
#include <KoToolManager.h>
#include <KoZoomAction.h>
#include <KoZoomController.h>
#include <tools/backgroundTool/KoPABackgroundTool.h>

#include "KPrDocument.h"
#include "KPrMasterPage.h"
#include "KPrNotes.h"
#include "KPrPage.h"
#include "KPrPageApplicationData.h"
#include "KPrPart.h"
#include "KPresenter.h"
#include "pagelayout/KPrPageLayouts.h"

#ifdef WITH_QTDBUS
#include "KPrViewAdaptor.h"
#endif

#include "KPrCustomSlideShows.h"
#include "KPrFactory.h"
#include "KPrHtmlExport.h"
#include "KPrDesignTab.h"
#include "KPrFormatTab.h"
#include "KPrPageLayoutWidget.h"
#include "KPrPageSelectStrategyActive.h"
#include "KPrPicturesImport.h"
#include "KPrShapeManagerDisplayMasterStrategy.h"
#include "KPrViewModeNotes.h"
#include "KPrViewModePresentation.h"
#include "KPrViewModeSlidesSorter.h"
#include "commands/KPrAnimationCreateCommand.h"
#include "ui/KPrConfigurePresenterViewDialog.h"
#include "ui/KPrConfigureSlideShowDialog.h"
#include "ui/KPrHtmlExportDialog.h"

#include "KPrPdfPrintJob.h"
#include "gemini/ViewModeSwitchEvent.h"

namespace
{
void configurePowerPointPanels(KPrView *view, int attempts = 30)
{
    if (qApp->property("headlessPdfExport").toBool()) {
        return;
    }
    if (!view->mainWindow() || !view->activePage()) {
        if (attempts > 0) {
            QTimer::singleShot(100, view, [view, attempts] { configurePowerPointPanels(view, attempts - 1); });
        }
        return;
    }
    auto *window = view->mainWindow();
    if (!window->property("stageModernScrollbars").toBool()) {
        window->setProperty("stageModernScrollbars", true);
        window->setStyleSheet(window->styleSheet() + QStringLiteral(
            "QScrollBar:vertical { background: palette(window); width: 12px; margin: 2px; border: none; }"
            "QScrollBar:horizontal { background: palette(window); height: 12px; margin: 2px; border: none; }"
            "QScrollBar::handle { background: palette(mid); border: none; border-radius: 4px; }"
            "QScrollBar::handle:vertical { min-height: 32px; }"
            "QScrollBar::handle:horizontal { min-width: 32px; }"
            "QScrollBar::handle:hover { background: palette(dark); }"
            "QScrollBar::handle:pressed { background: palette(highlight); }"
            "QScrollBar::handle:disabled { background: palette(midlight); }"
            "QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; border: none; background: transparent; }"
            "QScrollBar::add-page, QScrollBar::sub-page { background: transparent; border: none; }"
            "QAbstractScrollArea::corner { background: palette(window); border: none; }"));
    }
    // The Design tab builds its theme and variant galleries from the document,
    // so it is filled in once the ribbon and the master slides exist.
    auto *design = window->findChild<QWidget *>(QStringLiteral("stageDesignPage"));
    if (design && !design->property("stageDesignTabBuilt").toBool()) {
        design->setProperty("stageDesignTabBuilt", true);
        new KPrDesignTab(view, design);
    }

    auto *shapeFormatPage = window->findChild<QWidget *>(QStringLiteral("stageShapeFormatPage"));
    if (shapeFormatPage && !shapeFormatPage->property("stageFormatTabBuilt").toBool()) {
        shapeFormatPage->setProperty("stageFormatTabBuilt", true);
        new KPrFormatTab(view, shapeFormatPage);
    }

    // Chart Tools: the chart plugin fills the Design page itself, and the page
    // shows while a chart is selected.
    auto *chartDesignPage = window->findChild<QWidget *>(QStringLiteral("stageChartDesignPage"));
    if (chartDesignPage && !chartDesignPage->property("stageChartContextWatched").toBool()) {
        chartDesignPage->setProperty("stageChartContextWatched", true);
        KoPACanvasBase *canvas = view->kopaCanvas();
        KoSelection *selection = canvas ? canvas->shapeManager()->selection() : nullptr;
        // Creating the tool here is what lets the chart plugin fill the page;
        // the tool itself is not needed for the commands to work.
        if (KoToolBase *chartTool = canvas ? KoToolManager::instance()->toolById(canvas, QStringLiteral("ChartToolFactory_ID")) : nullptr) {
            chartDesignPage->setProperty("stageChartTabBuilt", true);
            QMetaObject::invokeMethod(chartTool, "configureRibbon", Qt::DirectConnection, Q_ARG(QWidget *, chartDesignPage));
        }
        if (selection) {
            QObject::connect(selection, &KoSelection::selectionChanged, chartDesignPage, [view, chartDesignPage] {
                KoPACanvasBase *canvas = view->kopaCanvas();
                if (!canvas) {
                    return;
                }
                bool chartSelected = false;
                const QList<KoShape *> shapes = canvas->shapeManager()->selection()->selectedShapes(KoFlake::StrippedSelection);
                for (KoShape *shape : shapes) {
                    // A chart is selected through one of its labels just as often
                    // as through the chart itself.
                    for (KoShape *candidate = shape; candidate && !chartSelected; candidate = candidate->parent()) {
                        chartSelected = candidate->shapeId() == QLatin1String(ChartShapeId);
                    }
                    if (chartSelected) {
                        break;
                    }
                }
                if (chartSelected && !chartDesignPage->property("stageChartTabBuilt").toBool()) {
                    // The chart plugin may only have been loaded after the view,
                    // when the first chart was inserted.
                    if (KoToolBase *chartTool = KoToolManager::instance()->toolById(canvas, QStringLiteral("ChartToolFactory_ID"))) {
                        chartDesignPage->setProperty("stageChartTabBuilt", true);
                        QMetaObject::invokeMethod(chartTool, "configureRibbon", Qt::DirectConnection, Q_ARG(QWidget *, chartDesignPage));
                    }
                }
                chartDesignPage->setProperty("ribbonContextActive", chartSelected);
            });
        }
    }

    auto *transitions = window->findChild<QWidget *>(QStringLiteral("stageTransitionsPage"));
    auto *animations = window->findChild<QWidget *>(QStringLiteral("stageAnimationsPage"));
    auto *insert = window->findChild<QWidget *>(QStringLiteral("stageInsertPage"));
    KoToolBase *tool = KoToolManager::instance()->toolById(view->kopaCanvas(), QStringLiteral("Animation Tool"));
    if (!transitions || !animations || !insert || !tool) {
        return;
    }
    QMetaObject::invokeMethod(tool, "configureRibbon", Qt::DirectConnection,
                              Q_ARG(QWidget *, transitions), Q_ARG(QWidget *, animations), Q_ARG(QWidget *, insert));
}
}

KPrView::KPrView(KPrPart *part, KPrDocument *document, QWidget *parent)
    : KoPAView(part, document, KoPAView::ModeBox, parent)
    , m_part(part)
    , m_presentationMode(new KPrViewModePresentation(this, kopaCanvas()))
    , m_normalMode(viewMode())
    , m_notesMode(new KPrViewModeNotes(this, kopaCanvas()))
    , m_slidesSorterMode(new KPrViewModeSlidesSorter(this, kopaCanvas()))
#ifdef WITH_QTDBUS
    , m_dbus(new KPrViewAdaptor(this))
#endif
{
    m_normalMode->setName(i18n("Normal"));
    auto *canvas = kopaCanvas()->canvasWidget();
    canvas->setGraphicsEffect(nullptr);
    canvas->setBackgroundRole(QPalette::AlternateBase);
    static_cast<KoPAViewModeNormal *>(m_normalMode)->setShowPageFrame(true);
    initGUI();
    initActions();
    initStatusBar();

    // Change strings because in Stage it's called slides and not pages
    actionCollection()->action("view_masterpages")->setText(i18n("Show Master Slides"));
    actionCollection()->action("import_document")->setText(i18n("Import Slideshow..."));
    actionCollection()->action("page_insertpage")->setText(i18n("Insert Slide"));
    actionCollection()->action("page_insertpage")->setIconText(i18n("New Slide"));
    actionCollection()->action("page_insertpage")->setToolTip(i18n("Insert a new slide after the current one"));
    actionCollection()->action("page_insertpage")->setWhatsThis(i18n("Insert a new slide after the current one"));
    actionCollection()->action("page_copypage")->setText(i18n("Copy Slide"));
    actionCollection()->action("page_copypage")->setToolTip(i18n("Copy the current slide"));
    actionCollection()->action("page_copypage")->setWhatsThis(i18n("Copy the current slide"));
    actionCollection()->action("page_deletepage")->setText(i18n("Delete Slide"));
    actionCollection()->action("page_deletepage")->setToolTip(i18n("Delete the current slide"));
    actionCollection()->action("page_deletepage")->setWhatsThis(i18n("Delete the current slide"));
    actionCollection()->action("format_masterpage")->setText(i18n("Master Slide..."));
    actionCollection()->action("page_previous")->setText(i18n("Previous Slide"));
    actionCollection()->action("page_previous")->setToolTip(i18n("Go to previous slide"));
    actionCollection()->action("page_previous")->setWhatsThis(i18n("Go to previous slide"));
    actionCollection()->action("page_next")->setText(i18n("Next Slide"));
    actionCollection()->action("page_next")->setToolTip(i18n("Go to next slide"));
    actionCollection()->action("page_next")->setWhatsThis(i18n("Go to next slide"));
    actionCollection()->action("page_first")->setText(i18n("First Slide"));
    actionCollection()->action("page_first")->setToolTip(i18n("Go to first slide"));
    actionCollection()->action("page_first")->setWhatsThis(i18n("Go to first slide"));
    actionCollection()->action("page_last")->setText(i18n("Last Slide"));
    actionCollection()->action("page_last")->setToolTip(i18n("Go to last slide"));
    actionCollection()->action("page_last")->setWhatsThis(i18n("Go to last slide"));
    actionCollection()->action("configure")->setText(i18n("Configure Stage..."));

    masterShapeManager()->setPaintingStrategy(new KPrShapeManagerDisplayMasterStrategy(masterShapeManager(), new KPrPageSelectStrategyActive(kopaCanvas())));

    connect(zoomController(), &KoZoomController::zoomChanged, this, &KPrView::zoomChanged);

    setAcceptDrops(true);
    QTimer::singleShot(0, this, [this] { configurePowerPointPanels(this); });
}

KPrView::~KPrView()
{
    stopPresentation();
    removeStatusBarItem(m_statusControls);
    delete m_statusControls;
    saveZoomConfig(zoomMode(), zoom());
    delete m_presentationMode;
    delete m_notesMode;
    delete m_slidesSorterMode;
}

KoViewConverter *KPrView::viewConverter(KoPACanvasBase *canvas)
{
    Q_ASSERT(viewMode());
    return viewMode()->viewConverter(canvas);
}

KPrDocument *KPrView::kprDocument() const
{
    return static_cast<KPrDocument *>(kopaDocument());
}

#ifdef WITH_QTDBUS
KPrViewAdaptor *KPrView::dbusObject() const
{
    return m_dbus;
}
#endif

KPrViewModePresentation *KPrView::presentationMode() const
{
    return m_presentationMode;
}

KPrViewModeSlidesSorter *KPrView::slidesSorter() const
{
    return m_slidesSorterMode;
}

bool KPrView::isPresentationRunning() const
{
    return (viewMode() == m_presentationMode);
}

void KPrView::drawOnPresentation()
{
    if (isPresentationRunning()) {
        m_presentationMode->presentationTool()->drawOnPresentation();
    }
}

void KPrView::highlightPresentation()
{
    if (isPresentationRunning()) {
        m_presentationMode->presentationTool()->highlightPresentation();
    }
}

void KPrView::blackPresentation()
{
    if (isPresentationRunning()) {
        m_presentationMode->presentationTool()->blackPresentation();
    }
}

void KPrView::insertPage()
{
    if (viewMode()->masterMode()) {
        KoPAView::insertPage();
        return;
    }
    auto *layouts = kopaDocument()->resourceManager()->resource(KPresenter::PageLayouts).value<KPrPageLayouts *>();
    KPrPageLayout *layout = layouts ? layouts->defaultContentLayout() : nullptr;
    // Keep insertion and placeholder creation together: one Undo removes the
    // complete slide, and Redo restores its editable title/content areas.
    kopaDocument()->beginMacro(kundo2_i18n("Insert Slide"));
    KoPAView::insertPage();
    if (auto *page = dynamic_cast<KPrPage *>(activePage()); page && layout)
        page->setLayout(layout, kopaDocument());
    kopaDocument()->endMacro();
}

void KPrView::showStatusBar(bool toggled)
{
    statusBar()->setVisible(toggled);
}

void KPrView::initGUI()
{
    // add page effect docker to the main window
    /*
    if (mainWindow()) {
        KPrPageLayoutDockerFactory pageLayoutFactory;
        KPrPageLayoutDocker *pageLayoutDocker = qobject_cast<KPrPageLayoutDocker*>( mainWindow()->createDockWidget( &pageLayoutFactory ) );
        pageLayoutDocker->setView( this );
    }
    }*/
    KoPABackgroundTool *designTool = dynamic_cast<KoPABackgroundTool *>(KoToolManager::instance()->toolById(kopaCanvas(), "KoPABackgroundTool"));
    if (designTool) {
        KPrPageLayoutWidget *plw = new KPrPageLayoutWidget();
        plw->setView(this);
        plw->setProperty("ribbonTargetPage", QStringLiteral("stageHomePage"));
        plw->setProperty("ribbonGroupOrder", 25);
        plw->setWindowTitle(i18n("Layout"));
        designTool->addOptionWidget(plw);
    }
    KConfigGroup group(KSharedConfig::openConfig(), "stage");
    if (!group.hasKey("State")) {
        QString state =
            "AAAA/wAAAAD9AAAAAgAAAAAAAAEHAAACdfwCAAAAA/sAAAAOAFQAbwBvAGwAQgBvAHgBAAAAUgAAAF8AAABIAP////"
            "sAAAAuAEsAbwBTAGgAYQBwAGUAQwBvAGwAbABlAGMAdABpAG8AbgBEAG8AYwBrAGUAcgEAAAC0AAAAZQAAAE0A////"
            "+wAAACoAZABvAGMAdQBtAGUAbgB0ACAAcwBlAGMAdABpAG8AbgAgAHYAaQBlAHcBAAABHAAAAasAAABvAP///"
            "wAAAAEAAADlAAACdfwCAAAAEPsAAAAgAFMAaABhAHAAZQAgAFAAcgBvAHAAZQByAHQAaQBlAHMAAAAAAP////8AAAAYAP////"
            "sAAAAiAFMAaABhAGQAbwB3ACAAUAByAG8AcABlAHIAdABpAGUAcwAAAAAA/////wAAAJ8A////+wAAACQAUwBpAG0AcABsAGUAIABUAGUAeAB0ACAARQBkAGkAdABvAHIAAAAAAP////"
            "8AAAFOAP////sAAAAwAEQAZQBmAGEAdQBsAHQAVABvAG8AbABBAHIAcgBhAG4AZwBlAFcAaQBkAGcAZQB0AQAAAFIAAABOAAAATgD////"
            "7AAAAIgBEAGUAZgBhAHUAbAB0AFQAbwBvAGwAVwBpAGQAZwBlAHQBAAAAowAAAGMAAABjAP////"
            "sAAAAqAFMAbgBhAHAARwB1AGkAZABlAEMAbwBuAGYAaQBnAFcAaQBkAGcAZQB0AQAAAQkAAABQAAAAUAD////"
            "7AAAAIgBTAHQAcgBvAGsAZQAgAFAAcgBvAHAAZQByAHQAaQBlAHMBAAABXAAAALcAAAC3AP////sAAAAWAFMAdAB5AGwAZQBEAG8AYwBrAGUAcgEAAAIWAAAAWAAAAFgA////"
            "+wAAABgAUwBsAGkAZABlACAAbABhAHkAbwB1AHQBAAACcQAAAFYAAABWAP////"
            "sAAAAoAFAAaQBjAHQAdQByAGUAVABvAG8AbABGAGEAYwB0AG8AcgB5AEkAZAEAAAN6AAAAMQAAAAAAAAAA+"
            "wAAACQAVABlAHgAdABUAG8AbwBsAEYAYQBjAHQAbwByAHkAXwBJAEQBAAADJwAAAIQAAAAAAAAAAPsAAAAoAEMAZQBsAGwAVABvAG8AbABPAHAAdABpAG8AbgBXAGkAZABnAGUAdAEAAALBAAA"
            "A6gAAAAAAAAAA+"
            "wAAADAASwBvAFAAQQBCAGEAYwBrAGcAcgBvAHUAbgBkAFQAbwBvAGwAVwBpAGQAZwBlAHQBAAADnQAAAFgAAAAAAAAAAPsAAAAeAEQAdQBtAG0AeQBUAG8AbwBsAFcAaQBkAGcAZQB0AQAAAqg"
            "AAAAaAAAAAAAAAAD7AAAAKABQAGEAdAB0AGUAcgBuAE8AcAB0AGkAbwBuAHMAVwBpAGQAZwBlAHQBAAACxQAAAIYAAAAAAAAAAPsAAAAoAEsAYQByAGIAbwBuAFAAYQB0AHQAZQByAG4AQwBoA"
            "G8AbwBzAGUAcgEAAANOAAAAXQAAAAAAAAAAAAADfgAAAnUAAAAEAAAABAAAAAgAAAAI/AAAAAEAAAACAAAAAQAAABYAbQBhAGkAbgBUAG8AbwBsAEIAYQByAQAAAAAAAAVwAAAAAAAAAAA=";
        group.writeEntry("State", state);
    }
    initZoomConfig();

    m_notesEditor = new QPlainTextEdit(this);
    m_notesEditor->setAccessibleName(i18n("Speaker Notes"));
    m_notesEditor->setPlaceholderText(i18n("Click to add notes"));
    const int notesMargins = qCeil(2 * m_notesEditor->document()->documentMargin()) + 2 * m_notesEditor->frameWidth();
    m_notesEditor->setMinimumHeight(3 * m_notesEditor->fontMetrics().lineSpacing() + notesMargins);
    m_notesEditor->setUndoRedoEnabled(false);
    m_notesEditor->setReadOnly(!koDocument()->isReadWrite());
    m_notesEditor->hide();
    setCanvasBottomPane(m_notesEditor);

    m_notesButton = new QToolButton(this);
    m_notesButton->setText(i18n("Notes"));
    m_notesButton->setCheckable(true);
    m_notesButton->setAutoRaise(true);
    connect(m_notesButton, &QToolButton::toggled, this, [this](bool open) {
        updateNotesPane();
        if (open && !m_notesEditor->isHidden()) {
            m_notesEditor->setFocus(Qt::ShortcutFocusReason);
        }
    });
    connect(m_notesEditor, &QPlainTextEdit::textChanged, this, &KPrView::saveInlineNotes);
    connect(proxyObject, &KoPAViewProxyObject::activePageChanged, this, &KPrView::connectSlideNotes);
    connectSlideNotes();
}

void KPrView::initStatusBar()
{
    statusBar()->setSizeGripEnabled(false);
    statusBar()->setFixedHeight(qMax(24, statusBar()->fontMetrics().height() + 6));
    auto *statusInfo = new QWidget(this);
    auto *infoLayout = new QHBoxLayout(statusInfo);
    infoLayout->setContentsMargins(6, 0, 6, 0);
    infoLayout->setSpacing(12);

    const QLocale locale = QLocale::system();
    QString language = locale.nativeLanguageName();
    if (!locale.nativeTerritoryName().isEmpty()) {
        language += QStringLiteral(" (%1)").arg(locale.nativeTerritoryName());
    }
    auto *languageLabel = new QLabel(language, statusInfo);
    languageLabel->setToolTip(i18n("Current language: %1", language));
    infoLayout->addWidget(languageLabel);

    auto *accessibilityLabel = new QLabel(i18n("Accessibility: Good to go"), statusInfo);
    accessibilityLabel->setToolTip(i18n("Accessibility status"));
    infoLayout->addWidget(accessibilityLabel);
    addStatusBarItem(statusInfo, 0);

    m_statusControls = new QWidget(this);
    auto *layout = new QHBoxLayout(m_statusControls);
    layout->setContentsMargins({});
    layout->setSpacing(2);

    const QSize iconSize(16, 16);
    const auto addButton = [this, layout, iconSize](QAction *action) {
        auto *button = new QToolButton(m_statusControls);
        button->setDefaultAction(action);
        button->setAutoRaise(true);
        button->setIconSize(iconSize);
        layout->addWidget(button);
    };
    m_notesButton->setIcon(KoRibbonIcons::forThemeIcon(QStringLiteral("document-edit")));
    m_notesButton->setIconSize(iconSize);
    m_notesButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    layout->addWidget(m_notesButton);
    layout->addSpacing(6);
    addButton(m_actionViewModeNormal);
    addButton(m_actionViewModeSlidesSorter);
    addButton(m_actionViewModeNotes);
    addButton(actionCollection()->action("slideshow_start_from_current"));
    layout->addSpacing(6);

    const auto addZoomAction = [this, &addButton](const QString &icon, const QString &text, auto callback) {
        auto *action = new QAction(KoRibbonIcons::forThemeIcon(icon), text, m_statusControls);
        connect(action, &QAction::triggered, this, callback);
        addButton(action);
    };
    addZoomAction(QStringLiteral("zoom-out"), i18n("Zoom Out"), [this] {
        zoomController()->zoomAction()->zoomOut();
    });
    auto *zoomWidget = takeStatusBarZoomWidget();
    layout->addWidget(zoomWidget);
    zoomWidget->show();
    addZoomAction(QStringLiteral("zoom-in"), i18n("Zoom In"), [this] {
        zoomController()->zoomAction()->zoomIn();
    });
    addZoomAction(QStringLiteral("zoom-fit-best"), i18n("Fit Slide"), [this] {
        zoomController()->setZoom(KoZoomMode::ZOOM_PAGE, 0);
    });

    addStatusBarItem(m_statusControls, 0, true);
}

void KPrView::setViewMode(KoPAViewMode *mode)
{
    KoPAView::setViewMode(mode);
    if (m_notesButton) {
        updateNotesPane();
    }
}

void KPrView::updateReadWrite(bool readwrite)
{
    KoPAView::updateReadWrite(readwrite);
    if (m_notesEditor) {
        m_notesEditor->setReadOnly(!readwrite);
    }
}

void KPrView::updateNotesPane()
{
    const bool available = viewMode() == m_normalMode && m_slideNotes;
    m_notesButton->setEnabled(available);
    const bool showNotes = available && m_notesButton->isChecked();
    m_notesEditor->setVisible(showNotes);
    if (showNotes && !m_notesPaneSized) {
        auto *splitter = static_cast<QSplitter *>(m_notesEditor->parentWidget());
        const int notesHeight = m_notesEditor->minimumHeight();
        splitter->setSizes({splitter->height() - splitter->handleWidth() - notesHeight, notesHeight});
        m_notesPaneSized = true;
    }
}

void KPrView::connectSlideNotes()
{
    disconnect(m_slideNotesChanged);
    m_slideNotes = nullptr;
    if (auto *page = dynamic_cast<KPrPage *>(activePage())) {
        if (auto *shape = page->pageNotes()->textShape()) {
            if (auto *data = qobject_cast<KoTextShapeDataBase *>(shape->userData())) {
                m_slideNotes = data->document();
            }
        }
    }

    const auto refresh = [this] {
        if (m_savingInlineNotes) {
            return;
        }
        const QString text = m_slideNotes ? m_slideNotes->toPlainText() : QString();
        if (m_notesEditor->toPlainText() != text) {
            const QSignalBlocker blocker(m_notesEditor);
            m_notesEditor->setPlainText(text);
        }
    };
    if (m_slideNotes) {
        m_slideNotesChanged = connect(m_slideNotes.data(), &QTextDocument::contentsChanged, this, refresh);
    }
    refresh();
    updateNotesPane();
}

void KPrView::saveInlineNotes()
{
    if (!m_slideNotes || !koDocument()->isReadWrite()) {
        return;
    }

    const QString previous = m_slideNotes->toPlainText();
    const QString edited = m_notesEditor->toPlainText();
    if (previous == edited) {
        return;
    }

    // Edit only the changed range so existing formatting elsewhere is preserved.
    qsizetype start = 0;
    while (start < qMin(previous.size(), edited.size()) && previous.at(start) == edited.at(start)) {
        ++start;
    }
    qsizetype oldEnd = previous.size();
    qsizetype newEnd = edited.size();
    while (oldEnd > start && newEnd > start && previous.at(oldEnd - 1) == edited.at(newEnd - 1)) {
        --oldEnd;
        --newEnd;
    }

    const QScopedValueRollback<bool> saving(m_savingInlineNotes, true);
    QTextCursor cursor(m_slideNotes.data());
    cursor.setPosition(int(start));
    cursor.setPosition(int(oldEnd), QTextCursor::KeepAnchor);
    cursor.insertText(edited.mid(start, newEnd - start));
    koDocument()->setModified(true);
}

void KPrView::initActions()
{
    setComponentName(KPrFactory::componentData().componentName(), KPrFactory::componentData().componentDisplayName());
    if (!koDocument()->isReadWrite())
        setXMLFile("calligrastage_readonly.rc");
    else
        setXMLFile("calligrastage.rc");

    // do special stage stuff here
    m_actionExportHtml = new QAction(i18n("Export as HTML..."), this);
    actionCollection()->addAction("file_export_html", m_actionExportHtml);
    connect(m_actionExportHtml, &QAction::triggered, this, &KPrView::exportToHtml);

    m_actionViewModeNormal = new QAction(m_normalMode->name(), this);
    m_actionViewModeNormal->setIcon(KoRibbonIcons::forThemeIcon(QStringLiteral("view-list-details"), koIcon("view-list-details")));
    m_actionViewModeNormal->setCheckable(true);
    m_actionViewModeNormal->setChecked(true);
    actionCollection()->setDefaultShortcut(m_actionViewModeNormal, QKeySequence("CTRL+F5"));
    actionCollection()->addAction("view_normal", m_actionViewModeNormal);
    connect(m_actionViewModeNormal, &QAction::triggered, this, &KPrView::showNormal);

    m_actionViewModeNotes = new QAction(KoRibbonIcons::forThemeIcon(QStringLiteral("document-edit")), i18n("Notes Page"), this);
    m_actionViewModeNotes->setCheckable(true);
    actionCollection()->setDefaultShortcut(m_actionViewModeNotes, QKeySequence("CTRL+F6"));
    actionCollection()->addAction("view_notes", m_actionViewModeNotes);
    connect(m_actionViewModeNotes, &QAction::triggered, this, &KPrView::showNotes);

    m_actionViewModeSlidesSorter = new QAction(m_slidesSorterMode->name(), this);
    m_actionViewModeSlidesSorter->setIcon(KoRibbonIcons::forThemeIcon(QStringLiteral("view-grid")));
    m_actionViewModeSlidesSorter->setCheckable(true);
    actionCollection()->setDefaultShortcut(m_actionViewModeSlidesSorter, QKeySequence("CTRL+F7"));
    actionCollection()->addAction("view_slides_sorter", m_actionViewModeSlidesSorter);
    connect(m_actionViewModeSlidesSorter, &QAction::triggered, this, &KPrView::showSlidesSorter);

    auto *readingAction = new KToggleAction(koIcon("zoom-in"), i18n("Larger, Bolder Equations"), this);
    readingAction->setToolTip(i18n("Enlarge equations and WMF/EMF diagrams by 13% and strengthen their strokes on screen. Printing and export keep the original appearance."));
    actionCollection()->addAction("view_equation_reading", readingAction);
    const KConfigGroup readingConfig(KPrFactory::componentData().config(), "Interface");
    readingAction->setChecked(readingConfig.readEntry("EquationReadingMode", true));
    kopaCanvas()->resourceManager()->setResource(KoCanvasResourceManager::EnhanceMetafileReadability, readingAction->isChecked());
    connect(readingAction, &QAction::toggled, this, [this](bool enabled) {
        kopaCanvas()->resourceManager()->setResource(KoCanvasResourceManager::EnhanceMetafileReadability, enabled);
        KConfigGroup config(KPrFactory::componentData().config(), "Interface");
        config.writeEntry("EquationReadingMode", enabled);
        config.sync();
        kopaCanvas()->canvasWidget()->update();
    });

    if (QAction *action = actionCollection()->action("view_masterpages"))
        actionCollection()->setDefaultShortcut(action, QKeySequence("CTRL+F8"));

    m_actionInsertPictures = new QAction(i18n("Insert Pictures as Slides..."), this);
    actionCollection()->addAction("insert_pictures", m_actionInsertPictures);
    connect(m_actionInsertPictures, &QAction::triggered, this, &KPrView::insertPictures);

    QActionGroup *viewModesGroup = new QActionGroup(this);
    viewModesGroup->addAction(m_actionViewModeNormal);
    viewModesGroup->addAction(m_actionViewModeNotes);
    viewModesGroup->addAction(m_actionViewModeSlidesSorter);

    m_actionCreateAnimation = new QAction(i18n("Create Appear Animation"), this);
    actionCollection()->addAction("edit_createanimation", m_actionCreateAnimation);
    connect(m_actionCreateAnimation, &QAction::triggered, this, &KPrView::createAnimation);

    m_actionEditCustomSlideShows = new QAction(i18n("Edit Custom Slide Shows..."), this);
    actionCollection()->addAction("edit_customslideshows", m_actionEditCustomSlideShows);
    connect(m_actionEditCustomSlideShows, &QAction::triggered, this, &KPrView::editCustomSlideShows);

    KActionMenu *actionStartPresentation = new KActionMenu(koIcon("view-presentation"), i18n("Start Presentation"), this);
    actionCollection()->addAction("slideshow_start", actionStartPresentation);
    connect(actionStartPresentation, &QAction::triggered, this, &KPrView::startPresentation); // for the toolbar button
    QAction *action = new QAction(i18n("From Current Slide"), this);
    action->setIcon(KoRibbonIcons::forThemeIcon(QStringLiteral("view-presentation"), koIcon("view-presentation")));
    actionCollection()->addAction("slideshow_start_from_current", action);
    action->setShortcut(QKeySequence("Shift+F5"));
    actionStartPresentation->addAction(action);
    connect(action, &QAction::triggered, this, &KPrView::startPresentation);
    action = new QAction(i18n("From First Slide"), this);
    action->setIcon(koIcon("view-presentation"));
    actionCollection()->addAction("slideshow_start_from_beginning", action);
    action->setShortcut(QKeySequence("F5"));
    actionStartPresentation->addAction(action);
    connect(action, &QAction::triggered, this, &KPrView::startPresentationFromBeginning);

    m_actionStopPresentation = new QAction(i18n("Stop presentation"), this);
    actionCollection()->addAction("slideshow_stop", m_actionStopPresentation);
    m_actionStopPresentation->setShortcut(Qt::Key_Escape);
    connect(m_actionStopPresentation, &QAction::triggered, this, &KPrView::stopPresentation);
    m_actionStopPresentation->setEnabled(false);

    KToggleAction *showStatusbarAction = new KToggleAction(i18n("Show Status Bar"), this);
    showStatusbarAction->setCheckedState(KGuiItem(i18n("Hide Status Bar")));
    showStatusbarAction->setToolTip(i18n("Shows or hides the status bar"));
    actionCollection()->addAction("showStatusBar", showStatusbarAction);
    connect(showStatusbarAction, &QAction::toggled, this, &KPrView::showStatusBar);

    // Update state of status bar action
    if (showStatusbarAction && statusBar()) {
        showStatusbarAction->setChecked(!statusBar()->isHidden());
    }

    action = new QAction(i18n("Configure Slide Show..."), this);
    actionCollection()->addAction("slideshow_configure", action);
    connect(action, &QAction::triggered, this, &KPrView::configureSlideShow);

    action = new QAction(i18n("Configure Presenter View..."), this);
    actionCollection()->addAction("slideshow_presenterview", action);
    connect(action, &QAction::triggered, this, &KPrView::configurePresenterView);

    m_actionDrawOnPresentation = new QAction(i18n("Draw on the presentation..."), this);
    actionCollection()->setDefaultShortcut(m_actionDrawOnPresentation, Qt::Key_P);
    m_actionDrawOnPresentation->setShortcutContext(Qt::ApplicationShortcut);
    actionCollection()->addAction("draw_on_presentation", m_actionDrawOnPresentation);
    connect(m_actionDrawOnPresentation, &QAction::triggered, this, &KPrView::drawOnPresentation);
    m_actionDrawOnPresentation->setEnabled(false);

    m_actionHighlightPresentation = new QAction(i18n("Highlight the presentation..."), this);
    actionCollection()->setDefaultShortcut(m_actionHighlightPresentation, Qt::Key_H);
    m_actionHighlightPresentation->setShortcutContext(Qt::ApplicationShortcut);
    actionCollection()->addAction("highlight_presentation", m_actionHighlightPresentation);
    connect(m_actionHighlightPresentation, &QAction::triggered, this, &KPrView::highlightPresentation);
    m_actionHighlightPresentation->setEnabled(false);

    m_actionBlackPresentation = new QAction(i18n("Blackscreen on the presentation..."), this);
    actionCollection()->setDefaultShortcut(m_actionBlackPresentation, Qt::Key_B);
    m_actionBlackPresentation->setShortcutContext(Qt::ApplicationShortcut);
    actionCollection()->addAction("black_presentation", m_actionBlackPresentation);
    connect(m_actionBlackPresentation, &QAction::triggered, this, &KPrView::blackPresentation);
    m_actionBlackPresentation->setEnabled(false);
}

bool KPrView::event(QEvent *event)
{
    switch (static_cast<int>(event->type())) {
    case ViewModeSwitchEvent::AboutToSwitchViewModeEvent: {
        ViewModeSynchronisationObject *syncObject = static_cast<ViewModeSwitchEvent *>(event)->synchronisationObject();
        if (activePage()) {
            syncObject->currentIndex = kopaDocument()->pageIndex(activePage());
            syncObject->shapes = shapeManager()->shapes();
            syncObject->initialized = true;
        }

        return true;
    }
    case ViewModeSwitchEvent::SwitchedToDesktopModeEvent: {
        ViewModeSynchronisationObject *syncObject = static_cast<ViewModeSwitchEvent *>(event)->synchronisationObject();
        if (syncObject->initialized) {
            shapeManager()->setShapes(syncObject->shapes);
            doUpdateActivePage(kopaDocument()->pageByIndex(syncObject->currentIndex, false));
            KoToolManager::instance()->switchToolRequested("InteractionTool");
        }

        return true;
    }
    }
    return QWidget::event(event);
}

void KPrView::startPresentation()
{
    m_actionDrawOnPresentation->setEnabled(true);
    m_actionHighlightPresentation->setEnabled(true);
    m_actionBlackPresentation->setEnabled(true);
    m_actionStopPresentation->setEnabled(true);
    setViewMode(m_presentationMode);
}

void KPrView::startPresentationFromBeginning()
{
    KPrDocument *doc = static_cast<KPrDocument *>(kopaDocument());
    QList<KoPAPageBase *> slideshow = doc->slideShow();
    if (!slideshow.isEmpty()) {
        setActivePage(slideshow.first());
    }
    startPresentation();
}

void KPrView::stopPresentation()
{
    m_actionDrawOnPresentation->setEnabled(false);
    m_actionHighlightPresentation->setEnabled(false);
    m_actionBlackPresentation->setEnabled(false);
    m_actionStopPresentation->setEnabled(false);

    if (isPresentationRunning()) {
        m_presentationMode->activateSavedViewMode();
    }
}

void KPrView::createAnimation()
{
    static int animationcount = 0;
    KoSelection *selection = kopaCanvas()->shapeManager()->selection();
    QList<KoShape *> selectedShapes = selection->selectedShapes();
    foreach (KoShape *shape, selectedShapes) {
        Q_UNUSED(shape);
        /*KPrShapeAnimationOld * animation = new KPrAnimationMoveAppear( shape, animationcount );
        KPrDocument * doc = static_cast<KPrDocument *>( kopaDocument() );
        KPrAnimationCreateCommand * command = new KPrAnimationCreateCommand( doc, animation );
        kopaCanvas()->addCommand( command );*/
    }
    animationcount = (animationcount + 1) % 3;
}

void KPrView::showNormal()
{
    setViewMode(m_normalMode);
    m_actionViewModeNormal->setChecked(true);
}

void KPrView::showNotes()
{
    // Make sure that we are not in master mode
    // since notes master is not supported yet
    if (viewMode()->masterMode()) {
        actionCollection()->action("view_masterpages")->setChecked(false);
        setMasterMode(false);
    }
    setViewMode(m_notesMode);
    m_actionViewModeNotes->setChecked(true);
}

void KPrView::showSlidesSorter()
{
    // Make sure that we are not in master mode
    // Sort master does not make sense
    if (viewMode()->masterMode()) {
        actionCollection()->action("view_masterpages")->setChecked(false);
        setMasterMode(false);
    }
    setViewMode(m_slidesSorterMode);
    m_actionViewModeSlidesSorter->setChecked(true);
}

void KPrView::editCustomSlideShows()
{
    slidesSorter()->setActiveCustomSlideShow(1);
    showSlidesSorter();
}

void KPrView::configureSlideShow()
{
    KPrDocument *doc = static_cast<KPrDocument *>(kopaDocument());
    KPrConfigureSlideShowDialog *dialog = new KPrConfigureSlideShowDialog(doc, this);

    if (dialog->exec() == QDialog::Accepted) {
        doc->setActiveCustomSlideShow(dialog->activeCustomSlideShow());
    }
    delete dialog;
}

void KPrView::configurePresenterView()
{
    KPrDocument *doc = static_cast<KPrDocument *>(kopaDocument());
    KPrConfigurePresenterViewDialog *dialog = new KPrConfigurePresenterViewDialog(doc, this);

    if (dialog->exec() == QDialog::Accepted) {
        doc->setPresentationMonitor(dialog->presentationMonitor());
        doc->setPresenterViewEnabled(dialog->presenterViewEnabled());
    }
    delete dialog;
}

void KPrView::exportToHtml()
{
    KPrHtmlExportDialog *dialog = new KPrHtmlExportDialog(kopaDocument()->pages(),
                                                          koDocument()->documentInfo()->aboutInfo("title"),
                                                          koDocument()->documentInfo()->authorInfo("creator"),
                                                          this);
    if (dialog->exec() == QDialog::Accepted && !dialog->checkedSlides().isEmpty()) {
        // Get the export directory
        QUrl directoryUrl = QFileDialog::getExistingDirectoryUrl();
        if (directoryUrl.isValid()) {
            KPrHtmlExport exportHtml;
            exportHtml.exportHtml(KPrHtmlExport::Parameter(dialog->templateUrl(),
                                                           this,
                                                           dialog->checkedSlides(),
                                                           directoryUrl,
                                                           dialog->author(),
                                                           dialog->title(),
                                                           dialog->slidesNames(),
                                                           dialog->openBrowser()));
        }
    }
}

KoPrintJob *KPrView::createPdfPrintJob()
{
    return new KPrPdfPrintJob(this);
}

void KPrView::insertPictures()
{
    // Make sure that we are in the normal mode and not on master pages
    setViewMode(m_normalMode);
    if (viewMode()->masterMode()) {
        setMasterMode(false);
    }
    KPrPicturesImport pictureImport;
    pictureImport.import(this);
}

void KPrView::initZoomConfig()
{
    KSharedConfigPtr config = KPrFactory::componentData().config();
    int m_zoom = 100;
    KoZoomMode::Mode m_zoomMode = KoZoomMode::ZOOM_PAGE;

    if (config->hasGroup("Interface")) {
        const KConfigGroup interface = config->group("Interface");
        m_zoom = interface.readEntry("Zoom", m_zoom);
        m_zoomMode = static_cast<KoZoomMode::Mode>(interface.readEntry("ZoomMode", (int)m_zoomMode));
    }
    zoomController()->setZoom(m_zoomMode, m_zoom / 100.);
    setZoom(m_zoomMode, m_zoom);
    centerPage();
}

void KPrView::zoomChanged(KoZoomMode::Mode mode, qreal zoom)
{
    setZoom(mode, qRound(zoom * 100.));
}

void KPrView::saveZoomConfig(KoZoomMode::Mode mode, int zoom)
{
    KSharedConfigPtr config = KPrFactory::componentData().config();

    if (config->hasGroup("Interface")) {
        KConfigGroup interface = config->group("Interface");
        interface.writeEntry("Zoom", zoom);
        interface.writeEntry("ZoomMode", (int)mode);
    }
}

void KPrView::setZoom(KoZoomMode::Mode zoomMode, int zoom)
{
    m_zoom = zoom;
    m_zoomMode = zoomMode;
}

int KPrView::zoom()
{
    return m_zoom;
}

KoZoomMode::Mode KPrView::zoomMode()
{
    return m_zoomMode;
}

void KPrView::restoreZoomConfig()
{
    zoomController()->setZoom(zoomMode(), zoom() / 100.);
    centerPage();
}

void KPrView::replaceActivePage(KoPAPageBase *page, KoPAPageBase *newActivePage)
{
    if (page == activePage()) {
        viewMode()->updateActivePage(newActivePage);
    }
}
