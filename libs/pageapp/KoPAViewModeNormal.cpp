/* This file is part of the KDE project
 * SPDX-FileCopyrightText: 2007-2008 Thorsten Zachmann <zachmann@kde.org>
 *
 * SPDX-License-Identifier: LGPL-2.0-or-later
 */

#include "KoPAViewModeNormal.h"

#include <QApplication>
#include <QKeyEvent>
#include <QPainter>
#include <QPainterPathStroker>
#include <QWidget>

#include "KoPACanvasBase.h"
#include "KoPADocument.h"
#include "KoPAMasterPage.h"
#include "KoPAPage.h"
#include "KoPAViewBase.h"
#include "commands/KoPAChangePageLayoutCommand.h"
#include <KoGridData.h>
#include <KoGuidesData.h>
#include <KoInteractionTool.h>
#include <KoSelection.h>
#include <KoShapeManager.h>
#include <KoShapePaintingContext.h>
#include <KoTextEditor.h>
#include <KoToolBase.h>
#include <KoToolManager.h>
#include <KoToolProxy.h>
#include <KoToolRegistry.h>
#include <KoViewConverter.h>

#include <algorithm>

namespace
{
KoShape *stageTextShapeBorderAt(KoPACanvasBase *canvas, const QPointF &point)
{
    auto *manager = canvas->shapeManager();
    const auto *converter = canvas->viewConverter();
    const QPointF viewPoint = converter->documentToView(point);
    const auto onBorder = [&](KoShape *shape) {
        if (!shape->isSelectable() || !shape->isEditable()
            || (shape->shapeId() != QLatin1String("TextShapeID") && shape->shapeId() != QLatin1String("KPrPlaceholderShapeId"))) {
            return false;
        }
        const QRectF rect(QPointF(), shape->size());
        const QTransform transform = shape->absoluteTransformation(nullptr);
        QPolygonF corners;
        for (const QPointF &corner : {rect.topLeft(), rect.topRight(), rect.bottomRight(), rect.bottomLeft()}) {
            corners << converter->documentToView(transform.map(corner));
        }
        QPainterPath border;
        border.addPolygon(corners);
        border.closeSubpath();
        QPainterPathStroker stroker;
        stroker.setWidth(10);
        return stroker.createStroke(border).contains(viewPoint);
    };
    KoShape *hit = manager->shapeAt(point);
    if (hit && hit != manager->selection()) {
        return onBorder(hit) ? hit : nullptr;
    }
    const QRectF area = converter->viewToDocument(QRectF(viewPoint - QPointF(5, 5), QSizeF(10, 10)));
    auto shapes = manager->shapesAt(area);
    std::sort(shapes.begin(), shapes.end(), KoShape::compareShapeZIndex);
    const auto found = std::find_if(shapes.crbegin(), shapes.crend(), onBorder);
    return found == shapes.crend() ? nullptr : *found;
}

bool canSelectStageTextBorder(KoPACanvasBase *canvas, const KoToolManager *tools)
{
    const QString tool = tools->activeToolId();
    return qApp->applicationName().contains(QLatin1String("stage"), Qt::CaseInsensitive) && canvas->document()->isReadWrite()
        && (tool == QLatin1String(KoInteractionTool_ID) || tool == QLatin1String("TextToolFactory_ID"));
}
}

KoPAViewModeNormal::KoPAViewModeNormal(KoPAViewBase *view, KoPACanvasBase *canvas)
    : KoPAViewMode(view, canvas)
    , m_masterMode(false)
    , m_savedPage(nullptr)
{
}

KoPAViewModeNormal::~KoPAViewModeNormal() = default;

void KoPAViewModeNormal::paint(KoPACanvasBase *canvas, QPainter &painter, const QRectF &paintRect)
{
#ifdef NDEBUG
    Q_UNUSED(canvas)
#else
    Q_ASSERT(m_canvas == canvas);
#endif

    painter.translate(-m_canvas->documentOffset());
    painter.setRenderHint(QPainter::Antialiasing);
    QRect clipRect = paintRect.translated(m_canvas->documentOffset()).toRect();
    painter.setClipRect(clipRect);

    painter.translate(m_canvas->documentOrigin().x(), m_canvas->documentOrigin().y());

    KoViewConverter *converter = m_view->viewConverter(m_canvas);
    QRectF updateRect = converter->viewToDocument(m_canvas->widgetToView(clipRect));
    const KoPageLayout &layout = activePageLayout();
    const QSizeF pageSize(layout.width, layout.height);
    if (m_showPageFrame) {
        const QRectF pageRect = converter->documentToView(QRectF(QPointF(), pageSize));
        painter.save();
        painter.setPen(m_canvas->canvasWidget()->palette().color(QPalette::Mid));
        painter.setBrush(Qt::NoBrush);
        painter.drawRect(pageRect.adjusted(-0.5, -0.5, 0.5, 0.5));
        painter.restore();
    }
    KoShapePaintingContext context;
    m_view->activePage()->paintBackground(painter, *converter, context);

    QRectF gridRect = QRectF(QPointF(), pageSize).intersected(updateRect);
    if (m_canvas->document()->gridData().paintGridInBackground()) {
        painter.setRenderHint(QPainter::Antialiasing, false);
        m_canvas->document()->gridData().paintGrid(painter, *converter, gridRect);
    }

    // paint the page margins
    paintMargins(painter, *converter);

    painter.setRenderHint(QPainter::Antialiasing);

    // paint the shapes
    if (m_view->activePage()->displayMasterShapes()) {
        m_canvas->masterShapeManager()->paint(painter, *converter, false);
    }
    m_canvas->shapeManager()->paint(painter, *converter, false);

    painter.setRenderHint(QPainter::Antialiasing, false);

    if (!m_canvas->document()->gridData().paintGridInBackground()) {
        m_canvas->document()->gridData().paintGrid(painter, *converter, gridRect);
    }
    m_canvas->document()->guidesData().paintGuides(painter, *converter, updateRect);

    painter.setRenderHint(QPainter::Antialiasing);
    m_toolProxy->paint(painter, *converter);
}

void KoPAViewModeNormal::tabletEvent(QTabletEvent *event, const QPointF &point)
{
    m_toolProxy->tabletEvent(event, point);
}

void KoPAViewModeNormal::mousePressEvent(QMouseEvent *event, const QPointF &point)
{
    auto *tools = KoToolManager::instance();
    if (event->button() == Qt::LeftButton && event->modifiers() == Qt::NoModifier && canSelectStageTextBorder(m_canvas, tools)) {
        if (KoShape *shape = stageTextShapeBorderAt(m_canvas, point)) {
            auto *manager = m_canvas->shapeManager();
            auto *selection = manager->selection();
            tools->switchToolRequested(KoInteractionTool_ID);
            // The move tool also accepts a press slightly outside the bounds
            // of an already selected shape.
            if (manager->shapeAt(point) != shape && !selection->isSelected(shape)) {
                selection->deselectAll();
                selection->select(shape);
            }
            m_placeholderClick = false;
            m_mousePressPoint = event->position();
            m_toolProxy->mousePressEvent(event, point);
            return;
        }
    }
    if (event->button() == Qt::LeftButton && m_canvas->document()->isReadWrite() && KoTextEditor::editTextShapeAt(m_canvas, point, event->modifiers())) {
        m_placeholderClick = false;
        m_toolProxy->mousePressEvent(event, point);
        return;
    }
    // Leave a shape editor before forwarding the press, so this same gesture
    // can select and drag another object instead of only changing tools on release.
    if (event->button() == Qt::LeftButton) {
        KoToolFactoryBase *factory = KoToolRegistry::instance()->value(tools->activeToolId());
        if (factory && factory->toolType().split(QLatin1Char(',')).contains(KoToolFactoryBase::dynamicToolType())) {
            KoShape *shape = m_canvas->shapeManager()->shapeAt(point);
            KoSelection *selection = m_canvas->shapeManager()->selection();
            bool editingInterior = shape && selection->isSelected(shape);
            if (editingInterior) {
                const QPointF margin = m_canvas->viewConverter()->viewToDocument(QPointF(8, 8));
                const QPointF localPoint = shape->absoluteTransformation(nullptr).inverted().map(point);
                editingInterior = shape->outlineRect().adjusted(margin.x(), margin.y(), -margin.x(), -margin.y()).contains(localPoint);
            }
            if (!editingInterior) {
                tools->switchToolRequested(KoInteractionTool_ID);
            }
        }
    }
    m_mousePressPoint = event->position();
    m_placeholderClick = false;
    if (!m_masterMode && event->button() == Qt::LeftButton && event->modifiers() == Qt::NoModifier
        && KoToolManager::instance()->activeToolId() == QLatin1String(KoInteractionTool_ID)) {
        KoShape *shape = m_canvas->shapeManager()->shapeAt(point);
        if (shape && (shape->shapeId() == QLatin1String("KPrPlaceholderShapeId")
                      || shape->shapeId() == QLatin1String("TextShapeID"))) {
            const QString type = shape->additionalAttribute("presentation:class");
            const QPointF margin = m_canvas->viewConverter()->viewToDocument(QPointF(8, 8));
            m_placeholderClick = (type == QLatin1String("title") || type == QLatin1String("outline")
                                  || type == QLatin1String("subtitle") || type == QLatin1String("text")
                                  || type == QLatin1String("notes"))
                && shape->outlineRect().adjusted(margin.x(), margin.y(), -margin.x(), -margin.y())
                       .contains(shape->absoluteTransformation(nullptr).inverted().map(point));
        }
    }
    m_toolProxy->mousePressEvent(event, point);
}

void KoPAViewModeNormal::mouseDoubleClickEvent(QMouseEvent *event, const QPointF &point)
{
    if (event->button() == Qt::LeftButton && m_canvas->document()->isReadWrite()) {
        if (event->modifiers() == Qt::NoModifier && canSelectStageTextBorder(m_canvas, KoToolManager::instance()) && stageTextShapeBorderAt(m_canvas, point)) {
            event->accept();
            return;
        }
        KoTextEditor::editTextShapeAt(m_canvas, point, event->modifiers());
    }
    m_toolProxy->mouseDoubleClickEvent(event, point);
}

void KoPAViewModeNormal::mouseMoveEvent(QMouseEvent *event, const QPointF &point)
{
    if ((event->position() - m_mousePressPoint).manhattanLength() >= QApplication::startDragDistance())
        m_placeholderClick = false;
    m_toolProxy->mouseMoveEvent(event, point);
    auto *tools = KoToolManager::instance();
    if (event->buttons() == Qt::NoButton && event->modifiers() == Qt::NoModifier && canSelectStageTextBorder(m_canvas, tools)) {
        auto *tool = tools->toolById(m_canvas, tools->activeToolId());
        KoShape *border = stageTextShapeBorderAt(m_canvas, point);
        const QCursor toolCursor = tool ? tool->cursor() : QCursor(Qt::ArrowCursor);
        const bool hasHandleCursor =
            tools->activeToolId() == QLatin1String(KoInteractionTool_ID) && toolCursor.shape() != Qt::ArrowCursor && toolCursor.shape() != Qt::IBeamCursor;
        if (border && !hasHandleCursor && border->allowedInteraction(KoShape::MoveAllowed, false)) {
            m_canvas->setCursor(Qt::SizeAllCursor);
        } else {
            m_canvas->setCursor(toolCursor);
        }
    }
}

void KoPAViewModeNormal::mouseReleaseEvent(QMouseEvent *event, const QPointF &point)
{
    const bool activatePlaceholder = m_placeholderClick && event->button() == Qt::LeftButton
        && event->modifiers() == Qt::NoModifier
        && (event->position() - m_mousePressPoint).manhattanLength() < QApplication::startDragDistance();
    m_placeholderClick = false;
    m_toolProxy->mouseReleaseEvent(event, point);
    if (activatePlaceholder) {
        KoShape *shape = m_canvas->shapeManager()->shapeAt(point);
        if (shape && (shape->shapeId() == QLatin1String("KPrPlaceholderShapeId")
                      || shape->shapeId() == QLatin1String("TextShapeID")) && shape->isEditable()) {
            KoSelection *selection = m_canvas->shapeManager()->selection();
            selection->deselectAll();
            selection->select(shape);
            KoToolManager::instance()->switchToolRequested(KoToolManager::instance()->preferredToolForSelection({shape}));
        }
    }
}

void KoPAViewModeNormal::shortcutOverrideEvent(QKeyEvent *event)
{
    if (m_canvas->document()->isReadWrite() && KoTextEditor::handleTextShapeKey(m_canvas, event)) {
        return;
    }
    m_toolProxy->shortcutOverrideEvent(event);
}

void KoPAViewModeNormal::keyPressEvent(QKeyEvent *event)
{
    if (m_canvas->document()->isReadWrite() && KoTextEditor::handleTextShapeKey(m_canvas, event)) {
        return;
    }
    m_toolProxy->keyPressEvent(event);

    if (!event->isAccepted()) {
        event->accept();

        switch (event->key()) {
        case Qt::Key_Home:
            m_view->navigatePage(KoPageApp::PageFirst);
            break;
        case Qt::Key_PageUp:
            m_view->navigatePage(KoPageApp::PagePrevious);
            break;
        case Qt::Key_PageDown:
            m_view->navigatePage(KoPageApp::PageNext);
            break;
        case Qt::Key_End:
            m_view->navigatePage(KoPageApp::PageLast);
            break;
        default:
            event->ignore();
            break;
        }
    }
}

void KoPAViewModeNormal::keyReleaseEvent(QKeyEvent *event)
{
    m_toolProxy->keyReleaseEvent(event);
}

void KoPAViewModeNormal::wheelEvent(QWheelEvent *event, const QPointF &point)
{
    m_toolProxy->wheelEvent(event, point);
}

void KoPAViewModeNormal::setMasterMode(bool master)
{
    m_masterMode = master;
    KoPAPage *page = dynamic_cast<KoPAPage *>(m_view->activePage());
    if (m_masterMode) {
        if (page) {
            m_view->doUpdateActivePage(page->masterPage());
            m_savedPage = page;
        }
    } else if (m_savedPage) {
        m_view->doUpdateActivePage(m_savedPage);
        m_savedPage = nullptr;
    }
}

bool KoPAViewModeNormal::masterMode()
{
    return m_masterMode;
}

void KoPAViewModeNormal::setShowPageFrame(bool show)
{
    m_showPageFrame = show;
    m_canvas->repaint();
}

void KoPAViewModeNormal::addShape(KoShape *shape)
{
    // the KoShapeController sets the active layer as parent
    KoPAPageBase *page(m_view->kopaDocument()->pageByShape(shape));

    bool isMaster = dynamic_cast<KoPAMasterPage *>(page) != nullptr;

    KoPAPage *p;
    if (page == m_view->activePage()) {
        m_view->kopaCanvas()->shapeManager()->addShape(shape);
    } else if (isMaster && (p = dynamic_cast<KoPAPage *>(m_view->activePage())) != nullptr) {
        if (p->masterPage() == page) {
            m_view->kopaCanvas()->masterShapeManager()->addShape(shape);
        }
    }
}

void KoPAViewModeNormal::removeShape(KoShape *shape)
{
    KoPAPageBase *page(m_view->kopaDocument()->pageByShape(shape));

    bool isMaster = dynamic_cast<KoPAMasterPage *>(page) != nullptr;

    KoPAPage *p;
    if (page == m_view->activePage()) {
        m_view->kopaCanvas()->shapeManager()->remove(shape);
    } else if (isMaster && (p = dynamic_cast<KoPAPage *>(m_view->activePage())) != nullptr) {
        if (p->masterPage() == page) {
            m_view->kopaCanvas()->masterShapeManager()->remove(shape);
        }
    }
}

void KoPAViewModeNormal::changePageLayout(const KoPageLayout &pageLayout, bool applyToDocument, KUndo2Command *parent)
{
    KoPAPageBase *page = m_view->activePage();
    KoPAMasterPage *masterPage = dynamic_cast<KoPAMasterPage *>(page);
    if (!masterPage) {
        masterPage = static_cast<KoPAPage *>(page)->masterPage();
    }

    new KoPAChangePageLayoutCommand(m_canvas->document(), masterPage, pageLayout, applyToDocument, parent);
}

void KoPAViewModeNormal::paintMargins(QPainter &painter, const KoViewConverter &converter)
{
    Q_UNUSED(painter);
    Q_UNUSED(converter);
}
