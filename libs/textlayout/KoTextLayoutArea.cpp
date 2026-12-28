/* This file is part of the KDE project
 * SPDX-FileCopyrightText: 2006-2010 Thomas Zander <zander@kde.org>
 * SPDX-FileCopyrightText: 2008, 2011 Thorsten Zachmann <zachmann@kde.org>
 * SPDX-FileCopyrightText: 2008 Girish Ramakrishnan <girish@forwardbias.in>
 * SPDX-FileCopyrightText: 2008 Roopesh Chander <roop@forwardbias.in>
 * SPDX-FileCopyrightText: 2007-2008 Pierre Ducroquet <pinaraf@pinaraf.info>
 * SPDX-FileCopyrightText: 2009-2011 KO GmbH <cbo@kogmbh.com>
 * SPDX-FileCopyrightText: 2009-2011 C. Boemann <cbo@boemann.dk>
 * SPDX-FileCopyrightText: 2010 Nandita Suri <suri.nandita@gmail.com>
 * SPDX-FileCopyrightText: 2010 Ajay Pundhir <ajay.pratap@iiitb.net>
 * SPDX-FileCopyrightText: 2011 Lukáš Tvrdý <lukas.tvrdy@ixonos.com>
 * SPDX-FileCopyrightText: 2011 Gopalakrishna Bhat A <gopalakbhat@gmail.com>
 * SPDX-FileCopyrightText: 2011 Stuart Dickson <stuart@furkinfantasic.net>
 *
 * SPDX-License-Identifier: LGPL-2.0-or-later
 */

#include "KoTextLayoutArea.h"
#include "KoTextLayoutArea_p.h"
#include "KoTextLayoutRootArea.h"
#include <KoShape.h>
#include <KoTextShapeDataBase.h>

#include "FrameIterator.h"
#include "KoCharAreaInfo.h"
#include "KoPointedAt.h"
#include "KoTextDocumentLayout.h"
#include "ListItemsHelper.h"
#include "RunAroundHelper.h"
#include "TableIterator.h"

#include <KoChangeTracker.h>
#include <KoChangeTrackerElement.h>
#include <KoCharacterStyle.h>
#include <KoInlineNote.h>
#include <KoInlineTextObjectManager.h>
#include <KoListStyle.h>
#include <KoParagraphStyle.h>
#include <KoTextPage.h>
#include <KoStyleManager.h>
#include <KoTableStyle.h>
#include <KoText.h>
#include <KoTextBlockData.h>
#include <KoTextDocument.h>
#include <KoTextSoftPageBreak.h>

#include <TextLayoutDebug.h>

#include <QFontMetrics>
#include <QFontMetricsF>
#include <QRegularExpression>
#include <QStyle>
#include <QTextCursor>
#include <QTextFragment>
#include <QTextFrame>
#include <QTextLayout>
#include <QTextList>
#include <QTextTable>

#include <algorithm>

extern int qt_defaultDpiY();
Q_DECLARE_METATYPE(QTextDocument *)

#define DropCapsAdditionalFormattingId 25602902
#define PresenterFontStretch 1.2

KoTextLayoutArea::KoTextLayoutArea(KoTextLayoutArea *p, KoTextDocumentLayout *documentLayout)
    : d(new Private)
{
    d->parent = p;
    d->documentLayout = documentLayout;
}

KoTextLayoutArea::~KoTextLayoutArea()
{
    qDeleteAll(d->tableAreas);
    qDeleteAll(d->footNoteAreas);
    qDeleteAll(d->preregisteredFootNoteAreas);
    qDeleteAll(d->generatedDocAreas);
    delete d->endNotesArea;
    delete d->startOfArea;
    delete d->endOfArea;
    delete d->copyEndOfArea;
    delete d;
}

KoPointedAt KoTextLayoutArea::hitTest(const QPointF &p, Qt::HitTestAccuracy accuracy) const
{
    // Edits invalidate the stored frame/block iterators before the scheduled
    // layout runs. Mouse events must not traverse that previous layout.
    const KoTextLayoutArea *root = this;
    while (root->d->parent) {
        root = root->d->parent;
    }
    const auto *rootArea = dynamic_cast<const KoTextLayoutRootArea *>(root);
    if (rootArea && rootArea->isDirty()) {
        return KoPointedAt();
    }
    QPointF point = p - QPointF(0, d->verticalAlignOffset);

    if (d->startOfArea == nullptr || d->endOfArea == nullptr) // No complete layout yet
        return KoPointedAt();

    KoPointedAt pointedAt;
    bool basicallyFound = false;

    QTextFrame::iterator it = d->startOfArea->it;
    QTextFrame::iterator stop = d->endOfArea->it;
    if (!stop.atEnd()) {
        if (!stop.currentBlock().isValid() || d->endOfArea->lineTextStart >= 0) {
            // Last thing we contain is a frame (table) or first part of a paragraph split in two
            // The stop point should be the object after that
            // However if stop is already atEnd we shouldn't increment further
            ++stop;
        }
    }
    int tableAreaIndex = 0;
    int tocIndex = 0;
    int footNoteIndex = 0;
    for (; it != stop && !it.atEnd(); ++it) {
        QTextBlock block = it.currentBlock();
        QTextTable *table = qobject_cast<QTextTable *>(it.currentFrame());
        QTextFrame *subFrame = it.currentFrame();

        if (table) {
            if (tableAreaIndex >= d->tableAreas.size()) {
                continue;
            }
            if (point.y() > d->tableAreas[tableAreaIndex]->top() && point.y() < d->tableAreas[tableAreaIndex]->bottom()) {
                return d->tableAreas[tableAreaIndex]->hitTest(point, accuracy);
            }
            ++tableAreaIndex;
            continue;
        } else if (subFrame) {
            if (it.currentFrame()->format().intProperty(KoText::SubFrameType) == KoText::AuxillaryFrameType) {
                if (point.y() > d->endNotesArea->top() && point.y() < d->endNotesArea->bottom()) {
                    pointedAt = d->endNotesArea->hitTest(point, accuracy);
                    return pointedAt;
                }
            }
            break;
        } else {
            if (!block.isValid())
                continue;
        }
        if (block.blockFormat().hasProperty(KoParagraphStyle::GeneratedDocument)) {
            // check if p is over table of content
            if (point.y() > d->generatedDocAreas[tocIndex]->top() && point.y() < d->generatedDocAreas[tocIndex]->bottom()) {
                pointedAt = d->generatedDocAreas[tocIndex]->hitTest(point, accuracy);
                pointedAt.position = block.position();
                return pointedAt;
            }
            ++tocIndex;
            continue;
        }
        if (basicallyFound) // a subsequent table or lines have now had their chance
            return pointedAt;

        QTextLayout *layout = block.layout();
        if (!layout || layout->lineCount() == 0) {
            continue;
        }
        QTextFrame::iterator next = it;
        ++next;
        if (next != stop && next.currentFrame() == nullptr && point.y() > layout->boundingRect().bottom()) {
            // just skip this block.
            continue;
        }

        for (int i = 0; i < layout->lineCount(); i++) {
            QTextLine line = layout->lineAt(i);
            if (block == d->startOfArea->it.currentBlock() && line.textStart() < d->startOfArea->lineTextStart) {
                continue; // this line is part of a previous layoutArea
            }
            if (point.y() > line.y() + line.height()) {
                pointedAt.position = block.position() + line.textStart() + line.textLength();
                if (block == d->endOfArea->it.currentBlock() && line.textStart() + line.textLength() >= d->endOfArea->lineTextStart) {
                    pointedAt.position = block.position() + line.xToCursor(point.x());
                    break; // this and following lines are part of a next layoutArea
                }
                continue;
            }
            if (accuracy == Qt::ExactHit && point.y() < line.y()) { // between lines
                return KoPointedAt();
            }
            const QRectF lineRect = line.naturalTextRect();
            if (accuracy == Qt::ExactHit && // left or right of line
                (point.x() < lineRect.left() || point.x() > lineRect.right())) {
                return KoPointedAt();
            }
            if (point.x() > lineRect.x() + lineRect.width() && layout->textOption().textDirection() == Qt::RightToLeft) {
                // totally right of RTL text means the position is the start of the text.
                // TODO how about the other side?
                pointedAt.position = block.position() + line.textStart();
                return pointedAt;
            }
            if (basicallyFound && point.y() < lineRect.y()) {
                // This was not same baseline so basicallyFound was correct
                return pointedAt;
            }
            if (point.x() > lineRect.x() + lineRect.width()) {
                // right of line
                basicallyFound = true;
                pointedAt.position = block.position() + line.textStart() + line.textLength();
                continue; // don't break as next line may be on same baseline
            }
            pointedAt.position = block.position() + line.xToCursor(point.x());
            QTextCursor tmpCursor(block);
            tmpCursor.setPosition(block.position() + line.xToCursor(point.x(), QTextLine::CursorOnCharacter) + 1);
            pointedAt.fillInLinks(tmpCursor, d->documentLayout->inlineTextObjectManager(), d->documentLayout->textRangeManager());
            return pointedAt;
        }
    }

    // and finally test the footnotes
    point -= QPointF(0, bottom() - d->footNotesHeight);
    while (footNoteIndex < d->footNoteAreas.length()) {
        // check if p is over foot notes area
        if (point.y() > 0 && point.y() < d->footNoteAreas[footNoteIndex]->bottom() - d->footNoteAreas[footNoteIndex]->top()) {
            pointedAt = d->footNoteAreas[footNoteIndex]->hitTest(point, accuracy);
            return pointedAt;
        }
        point -= QPointF(0, d->footNoteAreas[footNoteIndex]->bottom() - d->footNoteAreas[footNoteIndex]->top());
        ++footNoteIndex;
    }
    return pointedAt;
}

QVector<KoCharAreaInfo> KoTextLayoutArea::generateCharAreaInfos() const
{
    QVector<KoCharAreaInfo> result;
    if (d->startOfArea == nullptr || d->endOfArea == nullptr) { // We have not been completely layouted yet
        debugTextLayout << "called when not completely layouted yet";
        return result;
    }

    QTextFrame::iterator it = d->startOfArea->it;
    QTextFrame::iterator stop = d->endOfArea->it;

    int tableAreaIndex = 0;
    int tocIndex = 0;
    for (; it != stop && !it.atEnd(); ++it) {
        QTextTable *table = qobject_cast<QTextTable *>(it.currentFrame());
        if (table) {
            if (tableAreaIndex >= d->tableAreas.size()) {
                continue;
            }
            result.append(d->tableAreas[tableAreaIndex]->generateCharAreaInfos());
            ++tableAreaIndex;
            continue;
        }

        QTextFrame *subFrame = it.currentFrame();
        if (subFrame) {
            if (subFrame->format().intProperty(KoText::SubFrameType) == KoText::AuxillaryFrameType) {
                result.append(d->endNotesArea->generateCharAreaInfos());
            }
            continue;
        }

        QTextBlock block = it.currentBlock();
        if (!block.isValid()) {
            continue;
        }

        if (block.blockFormat().hasProperty(KoParagraphStyle::GeneratedDocument)) {
            result.append(d->generatedDocAreas[tocIndex]->generateCharAreaInfos());
            ++tocIndex;
            continue;
        }

        // TODO: also include header/paragraph numbering/bullet points
        QTextLayout *layout = block.layout();

        for (int i = 0; i < layout->lineCount(); ++i) {
            QTextLine line = layout->lineAt(i);
            if (block == d->startOfArea->it.currentBlock() && line.textStart() < d->startOfArea->lineTextStart) {
                continue; // this line is part of a previous layoutArea
            }
            if (block == d->endOfArea->it.currentBlock() && line.textStart() + line.textLength() >= d->endOfArea->lineTextStart) {
                break; // this and following lines are part of a next layoutArea
            }
            qreal xLeading;
            qreal xTrailing = line.cursorToX(line.textStart(), QTextLine::Trailing);
            for (int j = line.textStart(); j < line.textStart() + line.textLength(); ++j) {
                // TODO: support RTL
                xLeading = line.cursorToX(j, QTextLine::Leading);
                xTrailing = line.cursorToX(j, QTextLine::Trailing);
                QRectF rect(xLeading, line.y(), xTrailing - xLeading, line.height()); // TODO: at least height needs more work
                result.append(KoCharAreaInfo(rect, block.text().at(j)));
            }

            // TODO: perhaps only at end of paragraph (last qtextline) add linebreak, for in-paragraph linebreak
            // use real whitespace(s) found in original text (or see if forced linebreak)
            QRectF rect(xTrailing, line.y(), 1, line.height()); // TODO: better dummy width needed, with reasoning
            result.append(KoCharAreaInfo(rect, QLatin1Char('\n')));
        }
    }

    qreal footNoteYOffset = bottom() - d->footNotesHeight;
    foreach (KoTextLayoutNoteArea *footerArea, d->footNoteAreas) {
        QVector<KoCharAreaInfo> footNoteCharAreaInfos = footerArea->generateCharAreaInfos();
        QMutableVectorIterator<KoCharAreaInfo> it(footNoteCharAreaInfos);
        while (it.hasNext()) {
            KoCharAreaInfo &info = it.next();
            info.rect.translate(0, footNoteYOffset);
        }
        result.append(footNoteCharAreaInfos);
        footNoteYOffset += footerArea->bottom() - footerArea->top();
    }

    return result;
}

QRectF KoTextLayoutArea::selectionBoundingBox(QTextCursor &cursor) const
{
    QRectF retval(-5E6, top(), 105E6, 0);

    if (d->startOfArea == nullptr) // We have not been layouted yet
        return QRectF();
    if (d->endOfArea == nullptr) // no end area yet
        return QRectF();

    QTextFrame::iterator it = d->startOfArea->it;
    QTextFrame::iterator stop = d->endOfArea->it;
    if (!stop.atEnd()) {
        if (!stop.currentBlock().isValid() || d->endOfArea->lineTextStart >= 0) {
            // Last thing we show is a frame (table) or first part of a paragraph split in two
            // The stop point should be the object after that
            // However if stop is already atEnd we shouldn't increment further
            ++stop;
        }
    }

    QTextFrame *subFrame;
    int footNoteIndex = 0;
    qreal offset = bottom() - d->footNotesHeight;
    while (footNoteIndex < d->footNoteAreas.length()) {
        subFrame = d->footNoteFrames[footNoteIndex];
        if (cursor.selectionStart() >= subFrame->firstPosition() && cursor.selectionEnd() <= subFrame->lastPosition()) {
            return d->footNoteAreas[footNoteIndex]->selectionBoundingBox(cursor).translated(0, offset);
        }
        offset += d->footNoteAreas[footNoteIndex]->bottom() - d->footNoteAreas[footNoteIndex]->top();
        ++footNoteIndex;
    }

    int tableAreaIndex = 0;
    int tocIndex = 0;

    for (; it != stop && !it.atEnd(); ++it) {
        QTextBlock block = it.currentBlock();
        QTextTable *table = qobject_cast<QTextTable *>(it.currentFrame());
        QTextFrame *subFrame = it.currentFrame();

        if (table) {
            if (tableAreaIndex >= d->tableAreas.size()) {
                continue;
            }
            if (cursor.selectionEnd() < table->firstPosition()) {
                return retval.translated(0, d->verticalAlignOffset);
            }
            if (cursor.selectionStart() > table->lastPosition()) {
                ++tableAreaIndex;
                continue;
            }
            if (cursor.selectionStart() >= table->firstPosition() && cursor.selectionEnd() <= table->lastPosition()) {
                return d->tableAreas[tableAreaIndex]->selectionBoundingBox(cursor).translated(0, d->verticalAlignOffset);
            }
            if (cursor.selectionStart() >= table->firstPosition()) {
                retval = d->tableAreas[tableAreaIndex]->boundingRect();
            } else {
                retval |= d->tableAreas[tableAreaIndex]->boundingRect();
            }
            ++tableAreaIndex;
            continue;
        } else if (subFrame) {
            if (it.currentFrame()->format().intProperty(KoText::SubFrameType) == KoText::AuxillaryFrameType) {
                if (cursor.selectionEnd() < subFrame->firstPosition()) {
                    return retval.translated(0, d->verticalAlignOffset);
                }
                if (cursor.selectionStart() > subFrame->lastPosition()) {
                    break;
                }
                if (cursor.selectionStart() >= subFrame->firstPosition() && cursor.selectionEnd() <= subFrame->lastPosition()) {
                    return d->endNotesArea->selectionBoundingBox(cursor).translated(0, d->verticalAlignOffset);
                }
                break;
            }
        } else {
            if (!block.isValid())
                continue;
        }
        if (block.blockFormat().hasProperty(KoParagraphStyle::GeneratedDocument)) {
            if (cursor.selectionStart() <= block.position() && cursor.selectionEnd() >= block.position()) {
                retval |= d->generatedDocAreas[tocIndex]->boundingRect();
            }
            ++tocIndex;
            continue;
        }

        if (cursor.selectionEnd() < block.position()) {
            return retval.translated(0, d->verticalAlignOffset);
        }
        if (cursor.selectionStart() >= block.position() && cursor.selectionStart() < block.position() + block.length()) {
            QTextLine line = block.layout()->lineForTextPosition(cursor.selectionStart() - block.position());
            if (line.isValid()) {
                retval.setTop(line.y());
                retval.setBottom(line.y());
            }
        }
        if (cursor.selectionEnd() >= block.position() && cursor.selectionEnd() < block.position() + block.length()) {
            QTextLine line = block.layout()->lineForTextPosition(cursor.selectionEnd() - block.position());
            if (line.isValid()) {
                retval.setBottom(line.y() + line.height());
                if (line.ascent() == 0) {
                    // Block is empty from any visible content and has as such no height
                    // but in that case the block font defines line height
                    retval.setBottom(line.y() + 24);
                }

                if (cursor.selectionStart() == cursor.selectionEnd()) {
                    // We only have a caret so let's set the rect a bit more narrow
                    retval.setX(line.cursorToX(cursor.position() - block.position()));
                    retval.setWidth(1);
                }
            }
        }
        // if the full paragraph is selected to add it to the rect. This makes sure we get a rect for the case
        // where the end of the selection lies is a different area.
        if (cursor.selectionEnd() >= block.position() + block.length() && cursor.selectionStart() <= block.position()) {
            QTextLine line = block.layout()->lineForTextPosition(block.length() - 1);
            if (line.isValid()) {
                retval.setBottom(line.y() + line.height());
                if (line.ascent() == 0) {
                    // Block is empty from any visible content and has as such no height
                    // but in that case the block font defines line height
                    retval.setBottom(line.y() + 24);
                }
            }
        }
    }
    return retval.translated(0, d->verticalAlignOffset);
}

bool KoTextLayoutArea::isStartingAt(FrameIterator *cursor) const
{
    if (d->startOfArea) {
        return *d->startOfArea == *cursor;
    }

    return false;
}

QTextFrame::iterator KoTextLayoutArea::startTextFrameIterator() const
{
    return d->startOfArea->it;
}

QTextFrame::iterator KoTextLayoutArea::endTextFrameIterator() const
{
    return d->endOfArea->it;
}

int KoTextLayoutArea::startPosition() const
{
    const QTextFrame::iterator &it = d->startOfArea->it;
    return it.currentBlock().isValid() ? it.currentBlock().position() : it.currentFrame() ? it.currentFrame()->firstCursorPosition().position() : -1;
}

int KoTextLayoutArea::endPosition() const
{
    const QTextFrame::iterator &it = d->endOfArea->it;
    return it.currentBlock().isValid() ? it.currentBlock().position() : it.currentFrame() ? it.currentFrame()->firstCursorPosition().position() : -1;
}

void KoTextLayoutArea::backtrackKeepWithNext(FrameIterator *cursor)
{
    QTextFrame::iterator it = cursor->it;

    while (!(it == d->startOfArea->it)) {
        --it;
        QTextBlock block = it.currentBlock();
        QTextTable *table = qobject_cast<QTextTable *>(it.currentFrame());
        QTextFrame *subFrame = it.currentFrame();
        bool keepWithNext = false;
        if (table) {
            keepWithNext = table->format().boolProperty(KoTableStyle::KeepWithNext);
            // setBottom(tableArea->bottom() + d->footNotesHeight);
        } else if (subFrame) {
            Q_ASSERT(false); // there should never be an aux frame before normal layouted stuff
        } else if (block.isValid()) {
            keepWithNext = block.blockFormat().boolProperty(KoParagraphStyle::KeepWithNext);
            // setBottom(d->blockRects.last()->bottom() + d->footNotesHeight);
        }
        if (!keepWithNext) {
            cursor->it = ++it;
            break;
        }
    }
}

bool KoTextLayoutArea::layout(FrameIterator *cursor)
{
    qDeleteAll(d->tableAreas);
    d->tableAreas.clear();
    qDeleteAll(d->footNoteAreas);
    d->footNoteAreas.clear();
    qDeleteAll(d->preregisteredFootNoteAreas);
    d->preregisteredFootNoteAreas.clear();
    d->footNoteFrames.clear();
    d->preregisteredFootNoteFrames.clear();
    qDeleteAll(d->generatedDocAreas);
    d->generatedDocAreas.clear();
    d->blockRects.clear();
    delete d->endNotesArea;
    d->endNotesArea = nullptr;
    if (d->copyEndOfArea && !d->copyEndOfArea->isValid()) {
        delete d->copyEndOfArea;
        d->copyEndOfArea = nullptr;
    }
    if (d->endOfArea && d->endOfArea->isValid()) {
        delete d->copyEndOfArea;
        d->copyEndOfArea = new FrameIterator(d->endOfArea);
    }
    delete d->startOfArea;
    delete d->endOfArea;
    d->dropCapsWidth = 0;
    d->dropCapsDistance = 0;

    d->startOfArea = new FrameIterator(cursor);
    d->endOfArea = nullptr;
    d->y = top();
    d->neededWidth = 0;
    setBottom(top());
    d->bottomSpacing = 0;
    d->footNoteAutoCount = 0;
    d->footNotesHeight = 0;
    d->preregisteredFootNotesHeight = 0;
    d->prevBorder = nullptr;
    d->prevBorderPadding = 0;

    if (d->footNoteCursorFromPrevious) {
        KoTextLayoutNoteArea *footNoteArea = new KoTextLayoutNoteArea(d->continuedNoteFromPrevious, this, d->documentLayout);
        d->footNoteFrames.append(d->continuedNoteFromPrevious->textFrame());
        footNoteArea->setReferenceRect(left(), right(), 0, maximumAllowedBottom());
        footNoteArea->setAsContinuedArea(true);
        footNoteArea->layout(d->footNoteCursorFromPrevious);
        d->footNotesHeight += footNoteArea->bottom() - footNoteArea->top();
        d->footNoteAreas.append(footNoteArea);
    }
    while (!cursor->it.atEnd()) {
        QTextBlock block = cursor->it.currentBlock();
        QTextTable *table = qobject_cast<QTextTable *>(cursor->it.currentFrame());
        QTextFrame *subFrame = cursor->it.currentFrame();
        if (table) {
            QString masterPageName = table->frameFormat().property(KoTableStyle::MasterPageName).toString();
            bool masterPageNameChanged = !masterPageName.isEmpty() && masterPageName != cursor->masterPageName;
            if (!masterPageName.isEmpty()) {
                cursor->masterPageName = masterPageName;
            }

            if (!virginPage()) {
                int breaktype = table->frameFormat().intProperty(KoTableStyle::BreakBefore);
                bool samePageLayout = false;
                const QList<KoTextLayoutRootArea *> areas = d->documentLayout->rootAreas();
                if (!masterPageName.isEmpty() && !areas.isEmpty() && areas.last()->page()) {
                    samePageLayout = areas.last()->page()->hasSamePageLayout(masterPageName);
                }
                const bool forcePageBreak = breaktype == KoText::PageBreak || (masterPageNameChanged && !samePageLayout);
                if ((acceptsPageBreak() && forcePageBreak)
                    || (acceptsColumnBreak() && (breaktype == KoText::ColumnBreak))) {
                    d->endOfArea = new FrameIterator(cursor);
                    setBottom(d->y + d->footNotesHeight);
                    if (!d->blockRects.isEmpty()) {
                        d->blockRects.last().setBottom(d->y);
                    }
                    return false;
                }
            }

            // Let's create KoTextLayoutTableArea and let that handle the table
            KoTextLayoutTableArea *tableArea = new KoTextLayoutTableArea(table, this, d->documentLayout);
            d->tableAreas.append(tableArea);
            d->y += d->bottomSpacing;
            if (!d->blockRects.isEmpty()) {
                d->blockRects.last().setBottom(d->y);
            }
            // A table can be dragged away from the place the text flow gives it.
            // The offset is applied to the whole table area, so cells, borders,
            // caret positions and selection painting all move with the table.
            const QTextTableFormat tableFormat = table->format();
            const QPointF tableOffset(tableFormat.property(KoTableStyle::TableOffsetX).toReal(),
                                      tableFormat.property(KoTableStyle::TableOffsetY).toReal());
            // The offset is relative to the position the text flow gives the
            // table.  DOCX page anchors are converted to that relative offset
            // by the importer, which knows the section's top margin.
            const qreal tableTop = d->y + tableOffset.y();
            const qreal flowOffsetY = tableOffset.y();

            tableArea->setVirginPage(virginPage());
            tableArea->setReferenceRect(left() + tableOffset.x(), right() + tableOffset.x(), tableTop, maximumAllowedBottom());
            if (tableArea->layoutTable(cursor->tableIterator(table)) == false) {
                d->endOfArea = new FrameIterator(cursor);
                // The flow position of the table does not include the offset: the
                // text after the table keeps the place it would have had without it.
                const qreal tableBottom = tableArea->bottom();
                d->y = tableBottom - flowOffsetY;
                setBottom(qMax(d->y, tableBottom) + d->footNotesHeight);
                // Expand bounding rect so if we have content outside we show it
                expandBoundingLeft(tableArea->boundingRect().left());
                expandBoundingRight(tableArea->boundingRect().right());

                return false;
            }
            setVirginPage(false);
            // Expand bounding rect so if we have content outside we show it
            expandBoundingLeft(tableArea->boundingRect().left());
            expandBoundingRight(tableArea->boundingRect().right());
            d->bottomSpacing = 0;
            d->y = tableArea->bottom() - flowOffsetY;
            delete cursor->currentTableIterator;
            cursor->currentTableIterator = nullptr;
        } else if (subFrame) {
            if (subFrame->format().intProperty(KoText::SubFrameType) == KoText::AuxillaryFrameType) {
                Q_ASSERT(d->endNotesArea == nullptr);
                d->endNotesArea = new KoTextLayoutEndNotesArea(this, d->documentLayout);
                d->y += d->bottomSpacing;
                if (!d->blockRects.isEmpty()) {
                    d->blockRects.last().setBottom(d->y);
                }
                d->endNotesArea->setVirginPage(virginPage());
                d->endNotesArea->setReferenceRect(left(), right(), d->y, maximumAllowedBottom());
                if (d->endNotesArea->layout(cursor->subFrameIterator(subFrame)) == false) {
                    d->endOfArea = new FrameIterator(cursor);
                    d->y = d->endNotesArea->bottom();
                    setBottom(d->y + d->footNotesHeight);
                    // Expand bounding rect so if we have content outside we show it
                    expandBoundingLeft(d->endNotesArea->boundingRect().left());
                    expandBoundingRight(d->endNotesArea->boundingRect().right());
                    return false;
                }
                setVirginPage(false);
                // Expand bounding rect so if we have content outside we show it
                expandBoundingLeft(d->endNotesArea->boundingRect().left());
                expandBoundingRight(d->endNotesArea->boundingRect().right());
                d->bottomSpacing = 0;
                d->y = d->endNotesArea->bottom();
                delete cursor->currentSubFrameIterator;
                cursor->currentSubFrameIterator = nullptr;

                // we have layouted till the end of the document except for a blank block
                // which we should ignore
                ++(cursor->it);
                ++(cursor->it);
                break;
            }
        } else if (block.isValid()) {
            if (block.blockFormat().hasProperty(KoParagraphStyle::GeneratedDocument)) {
                QVariant data = block.blockFormat().property(KoParagraphStyle::GeneratedDocument);
                QTextDocument *generatedDocument = data.value<QTextDocument *>();
                // Generated indexes share the page's point-based paint device.
                // The default screen DPI otherwise changes tab and font metrics.
                generatedDocument->documentLayout()->setPaintDevice(documentLayout()->paintDevice());

                // Let's create KoTextLayoutArea and let it handle the generated document
                KoTextLayoutArea *area = new KoTextLayoutArea(this, documentLayout());
                d->generatedDocAreas.append(area);
                d->y += d->bottomSpacing;
                if (!d->blockRects.isEmpty()) {
                    d->blockRects.last().setBottom(d->y);
                }
                area->setVirginPage(virginPage());
                area->setAcceptsPageBreak(acceptsPageBreak());
                area->setAcceptsColumnBreak(acceptsColumnBreak());
                area->setReferenceRect(left(), right(), d->y, maximumAllowedBottom());
                QTextLayout *blayout = block.layout();
                blayout->beginLayout();
                QTextLine line = blayout->createLine();
                line.setNumColumns(0);
                line.setPosition(QPointF(left(), d->y));
                blayout->endLayout();

                if (area->layout(cursor->subFrameIterator(generatedDocument->rootFrame())) == false) {
                    cursor->lineTextStart = 1; // fake we are not done
                    d->endOfArea = new FrameIterator(cursor);
                    d->y = area->bottom();
                    setBottom(d->y + d->footNotesHeight);
                    // Expand bounding rect so if we have content outside we show it
                    expandBoundingLeft(area->boundingRect().left());
                    expandBoundingRight(area->boundingRect().right());
                    return false;
                }
                setVirginPage(false);
                // Expand bounding rect so if we have content outside we show it
                expandBoundingLeft(area->boundingRect().left());
                expandBoundingRight(area->boundingRect().right());
                d->bottomSpacing = 0;
                d->y = area->bottom();
                delete cursor->currentSubFrameIterator;
                cursor->lineTextStart = -1; // fake we are done
                cursor->currentSubFrameIterator = nullptr;
            } else {
                // FIXME this doesn't work for cells inside tables. We probably should make it more
                // generic to handle such cases too.
                QString masterPageName = block.blockFormat().property(KoParagraphStyle::MasterPageName).toString();
                bool masterPageNameChanged = !masterPageName.isEmpty() && masterPageName != cursor->masterPageName;
                if (!masterPageName.isEmpty()) {
                    cursor->masterPageName = masterPageName;
                }

                if (!virginPage()) {
                    int breaktype = block.blockFormat().intProperty(KoParagraphStyle::BreakBefore);
                    bool samePageLayout = false;
                    const QList<KoTextLayoutRootArea *> areas = d->documentLayout->rootAreas();
                    if (!masterPageName.isEmpty() && !areas.isEmpty() && areas.last()->page()) {
                        samePageLayout = areas.last()->page()->hasSamePageLayout(masterPageName);
                    }
                    const bool forcePageBreak = breaktype == KoText::PageBreak || (masterPageNameChanged && !samePageLayout);
                    if ((acceptsPageBreak() && forcePageBreak)
                        || (acceptsColumnBreak() && (breaktype == KoText::ColumnBreak))) {
                        d->endOfArea = new FrameIterator(cursor);
                        setBottom(d->y + d->footNotesHeight);
                        if (!d->blockRects.isEmpty()) {
                            d->blockRects.last().setBottom(d->y);
                        }
                        return false;
                    }
                }

                if (layoutBlock(cursor) == false) {
                    if (cursor->lineTextStart == -1) {
                        // Nothing was added so lets backtrack keep-with-next
                        backtrackKeepWithNext(cursor);
                    }
                    d->endOfArea = new FrameIterator(cursor);
                    setBottom(d->y + d->footNotesHeight);
                    d->blockRects.last().setBottom(d->y);
                    return false;
                }
                d->extraTextIndent = 0;

                int breaktype = block.blockFormat().intProperty(KoParagraphStyle::BreakAfter);
                if ((acceptsPageBreak() && (breaktype & KoText::PageBreak)) || (acceptsColumnBreak() && (breaktype & KoText::ColumnBreak))) {
                    Q_ASSERT(!cursor->it.atEnd());
                    QTextFrame::iterator nextIt = cursor->it;
                    ++nextIt;
                    bool wasIncremented = !nextIt.currentFrame();
                    if (wasIncremented)
                        cursor->it = nextIt;
                    d->endOfArea = new FrameIterator(cursor);
                    if (!wasIncremented)
                        ++(cursor->it);
                    setBottom(d->y + d->footNotesHeight);
                    d->blockRects.last().setBottom(d->y);
                    return false;
                }
            }
        }
        bool atEnd = cursor->it.atEnd();
        if (!atEnd) {
            ++(cursor->it);
        }
    }
    d->endOfArea = new FrameIterator(cursor);
    d->y = qMin(maximumAllowedBottom(), d->y + d->bottomSpacing);
    setBottom(d->y + d->footNotesHeight);
    if (!d->blockRects.isEmpty()) {
        d->blockRects.last().setBottom(d->y);
    }
    if (d->maximumAllowedWidth > 0) {
        d->right = d->left + d->neededWidth;
        d->maximumAllowedWidth = 0;
        setVirginPage(true);
        KoTextLayoutArea::layout(new FrameIterator(d->startOfArea));
    }
    return true; // we have layouted till the end of the frame
}

QTextLine KoTextLayoutArea::Private::restartLayout(QTextBlock &block, int lineTextStartOfLastKeep)
{
    QTextLayout *layout = block.layout();
    KoTextBlockData blockData(block);
    QPointF stashedCounterPosition = blockData.counterPosition();
    QVector<LineKeeper> stashedLines;
    QTextLine line;
    for (int i = 0; i < layout->lineCount(); i++) {
        QTextLine l = layout->lineAt(i);
        if (l.textStart() >= lineTextStartOfLastKeep) {
            break;
        }
        LineKeeper lk;
        lk.lineWidth = l.width();
        lk.columns = l.textLength();
        lk.position = l.position();
        stashedLines.append(lk);
    }
    layout->clearLayout();
    layout->beginLayout();
    line = layout->createLine();

    return recreatePartialLayout(block, stashedLines, stashedCounterPosition, line);
}

void KoTextLayoutArea::Private::stashRemainingLayout(QTextBlock &block,
                                                     int lineTextStartOfFirstKeep,
                                                     QVector<LineKeeper> &stashedLines,
                                                     QPointF &stashedCounterPosition)
{
    QTextLayout *layout = block.layout();
    KoTextBlockData blockData(block);
    stashedCounterPosition = blockData.counterPosition();
    QTextLine line;
    for (int i = 0; i < layout->lineCount(); i++) {
        QTextLine l = layout->lineAt(i);
        if (l.textStart() < lineTextStartOfFirstKeep) {
            continue;
        }
        LineKeeper lk;
        lk.lineWidth = l.width();
        lk.columns = l.textLength();
        lk.position = l.position();
        stashedLines.append(lk);
    }
}

QTextLine
KoTextLayoutArea::Private::recreatePartialLayout(QTextBlock &block, const QVector<LineKeeper> &stashedLines, QPointF &stashedCounterPosition, QTextLine &line)
{
    QTextLayout *layout = block.layout();
    KoTextBlockData blockData(block);
    documentLayout->allowPositionInlineObject(false);
    if (layout->lineCount() == 1) {
        blockData.setCounterPosition(stashedCounterPosition);
    }
    foreach (const LineKeeper &lk, stashedLines) {
        line.setLineWidth(lk.lineWidth);
        if (lk.columns != line.textLength()) {
            // As setNumColumns might break differently we only use it if setLineWidth doesn't give
            // the same textLength as we had before
            line.setNumColumns(lk.columns, lk.lineWidth);
        }
        line.setPosition(lk.position);

        line = layout->createLine();
        if (!line.isValid())
            break;
    }
    documentLayout->allowPositionInlineObject(true);
    return line;
}

static bool compareTab(const QTextOption::Tab &tab1, const QTextOption::Tab &tab2)
{
    return tab1.position < tab2.position;
}

static bool sameParagraphStyleContext(const QTextBlock &first, const QTextBlock &second)
{
    if (!first.isValid() || !second.isValid()
        || first.blockFormat().intProperty(KoParagraphStyle::StyleId) != second.blockFormat().intProperty(KoParagraphStyle::StyleId)) {
        return false;
    }
    const QTextCursor firstCursor(first);
    const QTextCursor secondCursor(second);
    if (firstCursor.currentFrame() != secondCursor.currentFrame()) {
        return false;
    }
    const QTextTable *table = firstCursor.currentTable();
    return !table || table->cellAt(firstCursor).firstPosition() == table->cellAt(secondCursor).firstPosition();
}

// layoutBlock() method is structured like this:
//
// 1) Setup various helper values
//   a) related to or influenced by lists
//   b) related to or influenced by dropcaps
//   c) related to or influenced by margins
//   d) related to or influenced by tabs
//   e) related to or influenced by borders
//   f) related to or influenced by list counters
// 2)layout each line (possibly restarting where we stopped earlier)
//   a) fit line into sub lines with as needed for text runaround
//   b) break if we encounter softbreak
//   c) make sure we keep above maximumAllowedBottom
//   d) calls addLine()
//   e) update dropcaps related variables
bool KoTextLayoutArea::layoutBlock(FrameIterator *cursor)
{
    QTextBlock block(cursor->it.currentBlock());
    KoTextBlockData blockData(block);
    KoParagraphStyle pStyle(block.blockFormat(), block.charFormat());
    int dropCapsAffectsNMoreLines = 0;
    qreal dropCapsPositionAdjust = 0.0;
    bool lastOfPreviousRun = (d->copyEndOfArea && d->copyEndOfArea->it.currentBlock() == block);

    KoText::Direction dir = pStyle.textProgressionDirection();
    if (dir == KoText::InheritDirection)
        dir = parentTextDirection();
    if (dir == KoText::AutoDirection)
        d->isRtl = block.text().isRightToLeft();
    else
        d->isRtl = dir == KoText::RightLeftTopBottom;

    // initialize list item stuff for this parag.
    QTextList *textList = block.textList();
    QTextListFormat listFormat;
    QTextCharFormat labelFormat;
    if (textList) {
        listFormat = textList->format();

        if (block.text().size() == 0 || d->documentLayout->wordprocessingMode()) {
            labelFormat = block.charFormat();
        } else {
            labelFormat = block.begin().fragment().charFormat();
        }

        if (d->documentLayout->styleManager()) {
            const int id = listFormat.intProperty(KoListStyle::CharacterStyleId);
            KoCharacterStyle *cs = d->documentLayout->styleManager()->characterStyle(id);
            if (cs) {
                cs->applyStyle(labelFormat);
                cs->ensureMinimalProperties(labelFormat);
            }
        }

        // fetch the text-properties of the label
        if (listFormat.hasProperty(KoListStyle::CharacterProperties)) {
            QVariant v = listFormat.property(KoListStyle::CharacterProperties);
            QSharedPointer<KoCharacterStyle> textPropertiesCharStyle = v.value<QSharedPointer<KoCharacterStyle>>();
            if (!textPropertiesCharStyle.isNull()) {
                textPropertiesCharStyle->applyStyle(labelFormat);
                textPropertiesCharStyle->ensureMinimalProperties(labelFormat);
            }
        }

        // Calculate the correct font point size taking into account the current
        // block format and the relative font size percent if the size is not absolute
        if (listFormat.hasProperty(KoListStyle::RelativeBulletSize)) {
            qreal percent = listFormat.property(KoListStyle::RelativeBulletSize).toDouble();
            labelFormat.setFontPointSize((percent * labelFormat.fontPointSize()) / 100.00);
        }

        QFont font(labelFormat.font(), d->documentLayout->paintDevice());

        if (!blockData.hasCounterData()) {
            ListItemsHelper lih(textList, font);
            lih.recalculateBlock(block);
        }
        blockData.setLabelFormat(labelFormat);
    } else { // make sure it is empty
        blockData.clearCounter();
    }

    QTextLayout *layout = block.layout();
    QTextOption option = layout->textOption();
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);

    option.setAlignment(QStyle::visualAlignment(d->isRtl ? Qt::RightToLeft : Qt::LeftToRight, pStyle.alignment()));
    if (d->isRtl) {
        option.setTextDirection(Qt::RightToLeft);
        // For right-to-left we need to make sure that trailing spaces are included into the QTextLine naturalTextWidth
        // and naturalTextRect calculation so they are proper handled in the RunAroundHelper. For left-to-right we do
        // not like to include trailing spaces in the calculations cause else justified text would not look proper
        // justified. Seems for right-to-left we have to accept that justified text will not look proper justified then.
        // only set it for justified text as otherwise we will cut of text at the beginning of the line
        if (pStyle.alignment() == Qt::AlignJustify) {
            option.setFlags(QTextOption::IncludeTrailingSpaces);
        }

    } else {
        option.setFlags(QTextOption::Flags());
        option.setTextDirection(Qt::LeftToRight);
    }

    option.setUseDesignMetrics(true);

    // Replacing format ranges invalidates the lines that restartLayout needs
    // when a justified paragraph continues in the next area.
    if (pStyle.alignment() == Qt::AlignJustify && cursor->lineTextStart == -1) {
        // Word permits roughly a quarter of a space to be absorbed when a
        // justified line has to accept one more word. Qt only expands spaces,
        // so pre-shrink them by that amount; the right margin still expands
        // the line normally, but the break points now follow Word's rules.
        QFont font = block.charFormat().font();
        if (!font.pointSizeF()) {
            font = pStyle.font();
        }
        // Build the format ranges from the block's text fragments rather than
        // from layout->formats(): a fresh QTextLayout reports no formats even
        // though the QTextDocument carries per-run character formats. Using
        // block.charFormat() for the whole block would silently drop run-level
        // font sizes, weights and colors (notably DOCX w:sz on theme-font runs).
        QVector<QTextLayout::FormatRange> ranges;
        for (QTextBlock::iterator it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            if (!fragment.isValid() || fragment.length() == 0 || fragment.charFormat().objectType() != QTextFormat::NoObject)
                continue;
            QTextLayout::FormatRange range;
            range.start = fragment.position() - block.position();
            range.length = fragment.length();
            range.format = fragment.charFormat();
            QFont fragmentFont = range.format.font();
            if (!fragmentFont.pointSizeF())
                fragmentFont = font;
            const QFontMetricsF fragmentMetrics(fragmentFont, documentLayout()->paintDevice());
            const qreal fragmentWordSpacing = -0.25 * fragmentMetrics.horizontalAdvance(QLatin1Char(' '));
            range.format.setProperty(QTextCharFormat::FontWordSpacing, fragmentWordSpacing);
            ranges.append(range);
        }
        if (!ranges.isEmpty())
            layout->setFormats(ranges);
    }

    //==========
    // Drop caps
    //==========

    d->dropCapsNChars = 0;
    if (cursor->lineTextStart == -1) {
        // first remove any drop-caps related formatting that's already there in the layout.
        // we'll do it all afresh now.
        QVector<QTextLayout::FormatRange> formatRanges = layout->formats();
        for (QVector<QTextLayout::FormatRange>::Iterator iter = formatRanges.begin(); iter != formatRanges.end();) {
            if (iter->format.boolProperty(DropCapsAdditionalFormattingId)) {
                iter = formatRanges.erase(iter);
            } else {
                ++iter;
            }
        }
        if (formatRanges.count() != layout->formats().count())
            layout->setFormats(formatRanges);
        bool dropCaps = pStyle.dropCaps();
        int dropCapsLength = pStyle.dropCapsLength();
        int dropCapsLines = pStyle.dropCapsLines();

        if (dropCaps && dropCapsLines > 1 && block.length() > 1) {
            QString blockText = block.text();
            d->dropCapsDistance = pStyle.dropCapsDistance();

            if (dropCapsLength == 0) { // means whole word is to be dropped
                int firstNonSpace = blockText.indexOf(QRegularExpression("[^ ]"));
                dropCapsLength = blockText.indexOf(QRegularExpression("\\W"), firstNonSpace);
            } else {
                // LibreOffice skips softbreaks but not spaces. We will do the same
                QTextCursor c1(block);
                c1.setPosition(block.position());
                c1.setPosition(c1.position() + 1, QTextCursor::KeepAnchor);

                KoTextSoftPageBreak *softPageBreak = dynamic_cast<KoTextSoftPageBreak *>(d->documentLayout->inlineTextObjectManager()->inlineTextObject(c1));
                if (softPageBreak) {
                    dropCapsLength++;
                }
            }
            dropCapsLength = qMin(dropCapsLength, blockText.length() - 1);

            if (dropCapsLength > 0) {
                // increase the size of the dropped chars
                QTextCursor blockStart(block);
                QTextLayout::FormatRange dropCapsFormatRange;
                dropCapsFormatRange.format = blockStart.charFormat();

                // find out lineHeight for this block.
                QTextBlock::iterator it = block.begin();
                QTextFragment lineRepresentative = it.fragment();
                qreal lineHeight = pStyle.lineHeightAbsolute();
                qreal dropCapsHeight = 0;
                if (lineHeight == 0) {
                    lineHeight = lineRepresentative.charFormat().fontPointSize();
                    qreal linespacing = pStyle.lineSpacing();
                    if (linespacing == 0) { // unset
                        qreal percent = pStyle.lineHeightPercent();
                        if (percent != 0)
                            linespacing = lineHeight * ((percent - 100) / 100.0);
                        else if (linespacing == 0)
                            linespacing = lineHeight * 0.2; // default
                    }
                    dropCapsHeight = linespacing * (dropCapsLines - 1);
                }
                const qreal minimum = pStyle.minimumLineHeight();
                if (minimum > 0.0) {
                    lineHeight = qMax(lineHeight, minimum);
                }

                dropCapsHeight += lineHeight * dropCapsLines;

                int dropCapsStyleId = pStyle.dropCapsTextStyleId();
                KoCharacterStyle *dropCapsCharStyle = nullptr;
                if (dropCapsStyleId > 0 && d->documentLayout->styleManager()) {
                    dropCapsCharStyle = d->documentLayout->styleManager()->characterStyle(dropCapsStyleId);
                    dropCapsCharStyle->applyStyle(dropCapsFormatRange.format);
                }

                QFont f(dropCapsFormatRange.format.font(), d->documentLayout->paintDevice());
                QString dropCapsText(block.text().left(dropCapsLength));
                f.setPointSizeF(dropCapsHeight);
                for (int i = 0; i < 5; ++i) {
                    QTextLayout tmplayout(dropCapsText, f);
                    tmplayout.setTextOption(option);
                    tmplayout.beginLayout();
                    QTextLine tmpline = tmplayout.createLine();
                    tmplayout.endLayout();
                    d->dropCapsWidth = tmpline.naturalTextWidth();

                    QFontMetricsF fm(f, documentLayout()->paintDevice());
                    QRectF rect = fm.tightBoundingRect(dropCapsText);
                    const qreal diff = dropCapsHeight - rect.height();
                    dropCapsPositionAdjust = rect.top() + fm.ascent();
                    if (qAbs(diff) < 0.5) // good enough
                        break;

                    const qreal adjustment = diff * (f.pointSizeF() / rect.height());
                    // warnTextLayout << "adjusting with" << adjustment;
                    f.setPointSizeF(f.pointSizeF() + adjustment);
                }

                dropCapsFormatRange.format.setFontPointSize(f.pointSizeF());
                dropCapsFormatRange.format.setProperty(DropCapsAdditionalFormattingId, (QVariant) true);
                dropCapsFormatRange.start = 0;
                dropCapsFormatRange.length = dropCapsLength;
                formatRanges.append(dropCapsFormatRange);
                layout->setFormats(formatRanges);

                d->dropCapsNChars = dropCapsLength;
                dropCapsAffectsNMoreLines = (d->dropCapsNChars > 0) ? dropCapsLines : 0;
            }
        }
    }

    //========
    // Margins
    //========
    qreal startMargin = block.blockFormat().leftMargin();
    qreal endMargin = block.blockFormat().rightMargin();
    if (d->isRtl) {
        qSwap(startMargin, endMargin);
    }
    d->indent = textIndent(block, textList, pStyle) + d->extraTextIndent;

    qreal labelBoxWidth = 0;
    qreal labelBoxIndent = 0;
    // Unnumbered outline headings use a list for document structure only.
    // Its default zero margin must not replace the named heading's indent.
    const bool unnumberedHeading = block.blockFormat().intProperty(KoParagraphStyle::OutlineLevel) > 0
        && block.blockFormat().boolProperty(KoParagraphStyle::UnnumberedListItem)
        && blockData.counterText().isEmpty();
    if (textList && !unnumberedHeading) {
        if (listFormat.boolProperty(KoListStyle::AlignmentMode)) {
            // according to odf 1.2 17.20 list margin should be used when paragraph margin is
            // not specified by the auto style (additionally LO/OO uses 0 as condition so we do too)
            int id = pStyle.styleId();
            bool set = false;
            if (id && d->documentLayout->styleManager()) {
                KoParagraphStyle *originalParagraphStyle = d->documentLayout->styleManager()->paragraphStyle(id);
                if (originalParagraphStyle->leftMargin() != startMargin) {
                    set = (startMargin != 0);
                }
            } else {
                set = (startMargin != 0);
            }
            if (!set) {
                startMargin = listFormat.doubleProperty(KoListStyle::Margin);
            }

            labelBoxWidth = blockData.counterWidth();
            Qt::Alignment align = static_cast<Qt::Alignment>(listFormat.intProperty(KoListStyle::Alignment));
            if (align == 0) {
                align = Qt::AlignLeft;
            }
            if (align & Qt::AlignLeft) {
                d->indent += labelBoxWidth;
            } else if (align & Qt::AlignHCenter) {
                d->indent += labelBoxWidth / 2;
            }
            labelBoxIndent = d->indent - labelBoxWidth;
        } else {
            labelBoxWidth = blockData.counterSpacing() + blockData.counterWidth();
        }
    }

    d->width = right() - left();
    d->width -= startMargin + endMargin;
    d->x = left() + (d->isRtl ? 0.0 : startMargin);

    d->documentLayout->clearInlineObjectRegistry(block);

    //========
    // Tabs
    //========
    // TODO this conversion is quite expensive to do, and doing it for each block is a performance nightmare.
    const QVector<KoText::Tab> tabs = pStyle.tabPositions();

    // Handle tabs relative to startMargin
    qreal tabOffset = -d->indent;
    if (!d->documentLayout->relativeTabs(block)) {
        tabOffset -= startMargin;
    }
    // Make a list of tabs that Qt can use
    QList<QTextOption::Tab> qTabs;
    // Note: Converting to Qt tabs is needed as long as we use Qt for layout, but we
    // loose the possibility to do leader chars.
    foreach (const KoText::Tab &kTab, tabs) {
        qreal value = kTab.position;
        if (value == MaximumTabPos) { // MaximumTabPos is used in index generators
            // note: we subtract right margin as this is where the tab should be
            // note: we subtract indent so tab is not relative to it
            // note: we subtract left margin so tab is not relative to it
            // if rtl the above left/right reasons swap but formula stays the same
            // -tabOfset is just to cancel that we add it next
            // -2 is to avoid wrap at right edge to the next line
            value = right() - left() - startMargin - endMargin - d->indent - tabOffset - 2;
        }

        // conversion here is required because Qt thinks in device units and we don't
        value *= qt_defaultDpiY() / 72.0;

        value += tabOffset * qt_defaultDpiY() / 72.0;

        // Word does not align tabbed text outside the text area: a right tab
        // stop past the right indent is treated as one at the right edge.  A
        // generated index keeps its page-number tab in the page margin, and
        // without this the numbers hang outside the body text.
        if (kTab.type == QTextOption::RightTab || kTab.type == QTextOption::DelimiterTab) {
            const qreal rightEdge = (d->width - d->indent) * qt_defaultDpiY() / 72.0;
            if (value > rightEdge) {
                value = rightEdge - 2.0 * qt_defaultDpiY() / 72.0; // stay clear of the wrap edge
            }
        }

        QTextOption::Tab tab;
        tab.position = value;
        tab.type = kTab.type;
        tab.delimiter = kTab.delimiter;
        qTabs.append(tab);
    }

    qreal presentationListTabValue(0.0); // for use in presentationListTabWorkaround

    // For some lists we need to add a special list tab according to odf 1.2 19.830
    if (textList && listFormat.intProperty(KoListStyle::LabelFollowedBy) == KoListStyle::ListTab) {
        qreal listTab = 0;
        if (listFormat.hasProperty(KoListStyle::TabStopPosition)) {
            listTab = listFormat.doubleProperty(KoListStyle::TabStopPosition);
            if (!d->documentLayout->relativeTabs(block)) {
                // How list tab is defined if fixed tabs:
                //        listTab
                //|>-------------------------|
                //           d->indent
                //         |---------<|
                //     LABEL                 TEXT STARTS HERE AND GOES ON
                //                    TO THE NEXT LINE
                //|>------------------|
                //     startMargin
                listTab -= startMargin;
            } else {
                // How list tab is defined if relative tabs:
                // It's relative to startMargin - list.startMargin
                //              listTab
                //       |>-------------------|
                //             d->indent
                //           |---------<|
                //       LABEL                 TEXT STARTS HERE AND GOES ON
                //                      TO THE NEXT LINE
                //|>--------------------|
                //     startMargin       |
                //       |>-------------|
                //          list.margin
                listTab -= listFormat.doubleProperty(KoListStyle::Margin);
            }
        }
        // How list tab is defined now:
        //                    listTab
        //                    |>-----|
        //           d->indent
        //         |---------<|
        //     LABEL                 TEXT STARTS HERE AND GOES ON
        //                    TO THE NEXT LINE
        //|>------------------|
        //     startMargin
        presentationListTabValue = listTab;
        listTab -= d->indent;

        // And now listTab is like this:
        //         x()
        //         |     listTab
        //         |>---------------|
        //           d->indent
        //         |---------<|
        //     LABEL                 TEXT STARTS HERE AND GOES ON
        //                    TO THE NEXT LINE
        //|>------------------|
        //     startMargin

        // conversion here is required because Qt thinks in device units and we don't
        listTab *= qt_defaultDpiY() / 72.0;

        QTextOption::Tab tab;
        tab.position = listTab;
        tab.type = d->isRtl ? QTextOption::RightTab : QTextOption::LeftTab;
        qTabs.append(tab);
    }

    // We need to sort as the MaximumTabPos may be converted to a value that really
    // should be in the middle, and listtab needs to be sorted in too
    std::sort(qTabs.begin(), qTabs.end(), compareTab);

    // Regular interval tabs. Since Qt doesn't handle regular interval tabs offset
    // by a fixed number we need to create the regular tabs ourselves.
    qreal tabStopDistance = pStyle.tabStopDistance() * qt_defaultDpiY() / 72.0;
    if (tabStopDistance <= 0) {
        tabStopDistance = d->documentLayout->defaultTabSpacing() * qt_defaultDpiY() / 72.0;
    }

    // Presentation paragraphs with a hanging indent first tab to the text
    // margin, then to regular stops measured from the text frame. Offsetting
    // every regular stop by the hanging indent shifts tabbed labels right.
    qreal regularTabOffset = tabOffset;
    if (!d->documentLayout->wordprocessingMode() && tabs.isEmpty() && d->indent < 0.0) {
        if (qTabs.isEmpty()) {
            QTextOption::Tab tab;
            tab.position = -d->indent * qt_defaultDpiY() / 72.0;
            qTabs.append(tab);
        }
        regularTabOffset = -d->indent - startMargin;
    }

    qreal regularSpacedTabPos = -d->indent * qt_defaultDpiY() / 72.0 - 0.1; // first possible position
    if (!qTabs.isEmpty()) {
        regularSpacedTabPos = qTabs.last().position;
    }

    regularSpacedTabPos -= regularTabOffset * qt_defaultDpiY() / 72.0;
    if (regularSpacedTabPos < 0) {
        regularSpacedTabPos = -int(-regularSpacedTabPos / tabStopDistance) * tabStopDistance;
    } else {
        regularSpacedTabPos = (int(regularSpacedTabPos / tabStopDistance) + 1) * tabStopDistance;
    }
    regularSpacedTabPos += regularTabOffset * qt_defaultDpiY() / 72.0;

    // Tabs beyond the right edge of the text area can never be reached by a
    // line, so generating them for every block is wasted work.  This used to
    // create roughly 150 tabs per paragraph (up to MaximumTabPos) and made
    // layouting large documents very slow.
    const qreal maximumTabPosition = qMax<qreal>(0.0, right() - left()) * qt_defaultDpiY() / 72.0;
    while (regularSpacedTabPos < maximumTabPosition) {
        QTextOption::Tab tab;
        tab.position = regularSpacedTabPos;
        qTabs.append(tab);
        regularSpacedTabPos += tabStopDistance;
    }

    option.setTabs(qTabs);

    // tabStopDistance was converted to Qt units above; do not scale it twice.
    option.setTabStopDistance(tabStopDistance);

    layout->setTextOption(option);

    // ==============
    // Possibly store the old layout of lines in case we end up splitting the paragraph at the same position
    // ==============
    QVector<LineKeeper> stashedLines;
    QPointF stashedCounterPosition;
    if (lastOfPreviousRun) {
        // we have been layouted before, and the block ended on the following page so better
        // stash the layout for later
        d->stashRemainingLayout(block, d->copyEndOfArea->lineTextStart, stashedLines, stashedCounterPosition);
    }

    // ==============
    // Setup line and possibly restart paragraph continuing from previous other area
    // ==============
    QTextLine line;
    if (cursor->lineTextStart == -1) {
        layout->beginLayout();
        line = layout->createLine();
        cursor->fragmentIterator = block.begin();
    } else {
        line = d->restartLayout(block, cursor->lineTextStart);
        d->indent = d->extraTextIndent;
    }

    if (block.blockFormat().boolProperty(KoParagraphStyle::UnnumberedListItem) && !unnumberedHeading) {
        // Unnumbered list items act like "following lines" in a numbered block
        d->indent = 0;
    }

    // ==============
    // List label/counter positioning
    // ==============
    if (textList && block.layout()->lineCount() == 1 && !block.blockFormat().boolProperty(KoParagraphStyle::UnnumberedListItem)) {
        // If first line in a list then set the counterposition. Following lines in the same
        // list-item have nothing to do with the counter.
        if (listFormat.boolProperty(KoListStyle::AlignmentMode) == false) {
            qreal minLabelWidth = listFormat.doubleProperty(KoListStyle::MinimumWidth);
            if (!d->isRtl) {
                d->x += listFormat.doubleProperty(KoListStyle::Indent) + minLabelWidth;
            }
            d->width -= listFormat.doubleProperty(KoListStyle::Indent) + minLabelWidth;
            d->indent += labelBoxWidth - minLabelWidth;
            blockData.setCounterPosition(QPointF(d->x + d->indent - labelBoxWidth, d->y));
        } else if (labelBoxWidth > 0.0 || blockData.counterText().length() > 0) {
            // Alignmentmode and there is a label (double check needed to account for both
            // picture bullets and non width chars)
            blockData.setCounterPosition(QPointF(d->x + labelBoxIndent, d->y));
            if (listFormat.intProperty(KoListStyle::LabelFollowedBy) == KoListStyle::ListTab
                && !presentationListTabWorkaround(textIndent(block, textList, pStyle), labelBoxWidth, presentationListTabValue)) {
                foreach (QTextOption::Tab tab, qTabs) {
                    qreal position = tab.position * 72. / qt_defaultDpiY();
                    if (position > 0.0) {
                        d->indent += position;
                        break;
                    }
                }

                // And finally it's like this:
                //                           x()
                //                     d->indent
                //                     |>-----|
                //      LABEL                 TEXT STARTS HERE AND GOES ON
                //                     TO THE NEXT LINE
                //|>------------------|
                //      startMargin
            } else if (listFormat.intProperty(KoListStyle::LabelFollowedBy) == KoListStyle::Space) {
                QFontMetrics fm(labelFormat.font(), d->documentLayout->paintDevice());
                d->indent += fm.boundingRect(' ').width();
            }
            // default needs to be no space so presentationListTabWorkaround above makes us go here
        }
    }

    // Whenever we relayout the markup layout becomes invalid
    blockData.setMarkupsLayoutValidity(KoTextBlockData::Misspell, false);
    blockData.setMarkupsLayoutValidity(KoTextBlockData::Grammar, false);

    // ==============
    // Now once we know the physical context we can work on the borders of the paragraph
    // ==============
    if (block.blockFormat().hasProperty(KoParagraphStyle::HiddenByTable)) {
        if (!d->blockRects.isEmpty()) {
            d->blockRects.last().setBottom(d->y);
        }
        d->y += d->bottomSpacing;
        d->bottomSpacing = 0;
        d->blockRects.append(QRectF(d->x, d->y, d->width, 10.0));
    } else {
        handleBordersAndSpacing(blockData, &block, pStyle);
    }

    // Expand bounding rect so if we have content outside we show it
    expandBoundingLeft(d->blockRects.last().x());
    expandBoundingRight(d->blockRects.last().right());

    // ==============
    // Create the lines of this paragraph
    // ==============
    RunAroundHelper runAroundHelper;
    runAroundHelper.setObstructions(documentLayout()->currentObstructions());
    qreal maxLineHeight = 0;
    qreal y_justBelowDropCaps = 0;
    bool anyLineAdded = false;
    int numBaselineShifts = 0;

    while (line.isValid()) {
        runAroundHelper.setLine(this, line);
        runAroundHelper.setObstructions(documentLayout()->currentObstructions());
        QRectF anchoringRect = d->blockRects.last();
        anchoringRect.setTop(d->anchoringParagraphContentTop);
        documentLayout()->setAnchoringParagraphContentRect(anchoringRect);
        anchoringRect.setLeft(left());
        anchoringRect.setWidth(right() - left());
        anchoringRect.setTop(d->anchoringParagraphTop);
        documentLayout()->setAnchoringParagraphRect(anchoringRect);
        documentLayout()->setAnchoringLayoutEnvironmentRect(layoutEnvironmentRect());
        runAroundHelper.fit(/* resetHorizontalPosition */ false, /* rightToLeft */ d->isRtl, QPointF(x(), d->y));

        documentLayout()->positionAnchorTextRanges(block.position() + line.textStart(), line.textLength(), block.document());
        qreal bottomOfText = line.y() + line.height();

        bool softBreak = false;
        bool moreInMiddle = d->y > maximumAllowedBottom() - 150;
        if (acceptsPageBreak() && !pStyle.nonBreakableLines() && moreInMiddle) {
            int softBreakPos = -1;
            QString text = block.text();
            int pos = text.indexOf(QChar::ObjectReplacementCharacter, line.textStart());

            while (pos >= 0 && pos <= line.textStart() + line.textLength()) {
                QTextCursor c1(block);
                c1.setPosition(block.position() + pos);
                c1.setPosition(c1.position() + 1, QTextCursor::KeepAnchor);

                KoTextSoftPageBreak *softPageBreak = dynamic_cast<KoTextSoftPageBreak *>(d->documentLayout->inlineTextObjectManager()->inlineTextObject(c1));
                if (softPageBreak) {
                    softBreakPos = pos;
                    break;
                }

                pos = text.indexOf(QChar::ObjectReplacementCharacter, pos + 1);
            }

            if (softBreakPos >= 0 && softBreakPos < line.textStart() + line.textLength()) {
                line.setNumColumns(softBreakPos - line.textStart() + 1, line.width());
                softBreak = true;
                // if the softBreakPos is at the start of the line stop here so
                // we don't add a line here. That fixes the problem that e.g. the counter is before
                // the page break and the text is after the page break
                if (!virginPage() && softBreakPos == 0) {
                    d->recreatePartialLayout(block, stashedLines, stashedCounterPosition, line);
                    layout->endLayout();
                    return false;
                }
            }
        }

        if (documentLayout()->anchoringSoftBreak() <= block.position() + line.textStart() + line.textLength()) {
            // don't add an anchor that has been moved away
            line.setNumColumns(documentLayout()->anchoringSoftBreak() - block.position() - line.textStart(), line.width());
            softBreak = true;
            // if the softBreakPos is at the start of the block stop here so
            // we don't add a line here. That fixes the problem that e.g. the counter is before
            // the page break and the text is after the page break
            if (!virginPage() && documentLayout()->anchoringSoftBreak() == block.position()) {
                d->recreatePartialLayout(block, stashedLines, stashedCounterPosition, line);
                layout->endLayout();
                return false;
            }
        }

        // Empty paragraphs (including the ODF loader's zero-width space)
        // have no ink to clip. Fit their actual line box, since Qt's rounded
        // glyph height can push the last blank line onto a page of its own.
        if (bottomOfText > maximumAllowedBottom() && labelBoxWidth <= 0.0 && blockData.counterText().isEmpty()
            && (block.length() == 1 || (block.length() == 2 && block.text().at(0) == QChar(0x200b)))) {
            bottomOfText = line.y() + addLine(line, cursor, block, pStyle, blockData, true);
        }
        findFootNotes(block, line, bottomOfText);
        if (bottomOfText > maximumAllowedBottom()) {
            // We can not fit line within our allowed space
            // in case we resume layout on next page the line is reused later
            // but if not then we need to make sure the line becomes invisible
            // we use d->maximalAllowedBottom because we want to be below
            // footnotes too.
            if (!virginPage() && pStyle.nonBreakableLines()) {
                line.setPosition(QPointF(x(), d->maximalAllowedBottom));
                cursor->lineTextStart = -1;
                d->recreatePartialLayout(block, stashedLines, stashedCounterPosition, line);
                layout->endLayout();
                clearPreregisteredFootNotes();
                return false; // to indicate block was not done!
            }
            if (!virginPage() && pStyle.orphanThreshold() != 0 && pStyle.orphanThreshold() > numBaselineShifts) {
                line.setPosition(QPointF(x(), d->maximalAllowedBottom));
                cursor->lineTextStart = -1;
                d->recreatePartialLayout(block, stashedLines, stashedCounterPosition, line);
                layout->endLayout();
                clearPreregisteredFootNotes();
                return false; // to indicate block was not done!
            }
            if (!virginPage() || anyLineAdded) {
                line.setPosition(QPointF(x(), d->maximalAllowedBottom));
                d->recreatePartialLayout(block, stashedLines, stashedCounterPosition, line);
                layout->endLayout();
                clearPreregisteredFootNotes();
                return false; // to indicate block was not done!
            }
        }
        confirmFootNotes();
        anyLineAdded = true;
        maxLineHeight = qMax(maxLineHeight, addLine(line, cursor, block, pStyle, blockData));

        // Auto-width text must accommodate each line's own margins. A
        // nested list item can start farther in than the final paragraph.
        d->neededWidth = qMax(d->neededWidth, startMargin + endMargin + line.naturalTextWidth() + d->indent);

        if (!runAroundHelper.stayOnBaseline() && !(block.blockFormat().hasProperty(KoParagraphStyle::HiddenByTable) && block.length() <= 1)) {
            d->y += maxLineHeight;
            maxLineHeight = 0;
            d->indent = 0;
            d->extraTextIndent = 0;
            ++numBaselineShifts;
        }

        // drop caps
        if (d->dropCapsNChars > 0) { // we just laid out the dropped chars
            y_justBelowDropCaps = d->y; // save the y position just below the dropped characters
            d->y = line.y(); // keep the same y for the next line
            line.setPosition(line.position() - QPointF(0, dropCapsPositionAdjust));
            d->dropCapsNChars -= line.textLength();
        } else if (dropCapsAffectsNMoreLines > 0) { // we just laid out a drop-cap-affected line
            dropCapsAffectsNMoreLines--;
            if (dropCapsAffectsNMoreLines == 0) { // no more drop-cap-affected lines
                if (d->y < y_justBelowDropCaps)
                    d->y = y_justBelowDropCaps; // make sure d->y is below the dropped characters
                y_justBelowDropCaps = 0;
                d->dropCapsWidth = 0;
                d->dropCapsDistance = 0;
            }
        }
        documentLayout()->positionAnchoredObstructions();

        // line fitted so try and do the next one
        line = layout->createLine();
        if (!line.isValid()) {
            break; // no more line means our job is done
        }
        cursor->lineTextStart = line.textStart();

        if (softBreak) {
            d->recreatePartialLayout(block, stashedLines, stashedCounterPosition, line);
            layout->endLayout();
            return false; // page-break means we need to start again on the next page
        }
    }

    d->bottomSpacing = pStyle.bottomMargin();
    const QTextBlock nextBlock = block.next();
    if (pStyle.value(KoParagraphStyle::ContextualSpacing).toBool() && sameParagraphStyleContext(block, nextBlock)) {
        d->bottomSpacing = 0;
    }

    layout->endLayout();
    setVirginPage(false);
    cursor->lineTextStart = -1; // set lineTextStart to -1 and returning true indicate new block
    block.setLineCount(layout->lineCount());
    return true;
}

bool KoTextLayoutArea::presentationListTabWorkaround(qreal indent, qreal labelBoxWidth, qreal presentationListTabValue)
{
    if (!d->documentLayout->wordprocessingMode() && indent < 0.0) {
        // Impress / Powerpoint expects the label to be before the text
        if (indent + labelBoxWidth >= presentationListTabValue) {
            // but here is an unforeseen overlap with normal text
            return true;
        }
    }
    return false;
}

qreal KoTextLayoutArea::textIndent(const QTextBlock &block, QTextList *textList, const KoParagraphStyle &pStyle) const
{
    if (pStyle.autoTextIndent()) {
        // if auto-text-indent is set,
        // return an indent approximately 3-characters wide as per current font
        QTextCursor blockCursor(block);
        qreal guessGlyphWidth = QFontMetricsF(blockCursor.charFormat().font()).boundingRect('x').width();
        return guessGlyphWidth * 3;
    }

    qreal blockTextIndent = block.blockFormat().textIndent();

    const bool unnumberedHeading = block.blockFormat().intProperty(KoParagraphStyle::OutlineLevel) > 0
        && block.blockFormat().boolProperty(KoParagraphStyle::UnnumberedListItem);
    if (textList && !unnumberedHeading && textList->format().boolProperty(KoListStyle::AlignmentMode)) {
        // according to odf 1.2 17.20 list text indent should be used when paragraph text indent is
        // not specified (additionally LO/OO uses 0 as condition so we do too)
        int id = pStyle.styleId();
        bool set = false;
        if (id && d->documentLayout->styleManager()) {
            KoParagraphStyle *originalParagraphStyle = d->documentLayout->styleManager()->paragraphStyle(id);
            if (originalParagraphStyle->textIndent() != blockTextIndent) {
                set = (blockTextIndent != 0);
            }
        } else {
            set = (blockTextIndent != 0);
        }
        if (!set) {
            return textList->format().doubleProperty(KoListStyle::TextIndent);
        }
    }
    return blockTextIndent;
}

void KoTextLayoutArea::setExtraTextIndent(qreal extraTextIndent)
{
    d->extraTextIndent = extraTextIndent;
}

qreal KoTextLayoutArea::x() const
{
    if (d->isRtl) {
        return d->x;
    } else {
        if (d->dropCapsNChars > 0 || d->dropCapsWidth == 0)
            return d->x + d->indent;
        else
            return d->x + d->indent + d->dropCapsWidth + d->dropCapsDistance;
    }
}

qreal KoTextLayoutArea::width() const
{
    if (d->dropCapsNChars > 0) {
        return d->dropCapsWidth;
    }
    qreal width = d->width;
    if (d->maximumAllowedWidth > 0) {
        // lets use that instead but remember all the indent stuff we have calculated
        width = d->width - (d->right - d->left) + d->maximumAllowedWidth;
    }
    return width - d->indent - d->dropCapsWidth - d->dropCapsDistance;
}

void KoTextLayoutArea::setAcceptsPageBreak(bool accept)
{
    d->acceptsPageBreak = accept;
}

bool KoTextLayoutArea::acceptsPageBreak() const
{
    return d->acceptsPageBreak;
}

void KoTextLayoutArea::setAcceptsColumnBreak(bool accept)
{
    d->acceptsColumnBreak = accept;
}

bool KoTextLayoutArea::acceptsColumnBreak() const
{
    return d->acceptsColumnBreak;
}

void KoTextLayoutArea::setVirginPage(bool virgin)
{
    d->virginPage = virgin;
}

bool KoTextLayoutArea::virginPage() const
{
    return d->virginPage;
}

void KoTextLayoutArea::setVerticalAlignOffset(qreal offset)
{
    d->boundingRect.setTop(d->top + qMin(qreal(0.0), offset));
    d->boundingRect.setBottom(d->bottom + qMax(qreal(0.0), offset));
    Q_ASSERT_X(d->boundingRect.top() <= d->boundingRect.bottom(), __FUNCTION__, "Bounding-rect is not normalized");
    d->verticalAlignOffset = offset;
}

qreal KoTextLayoutArea::verticalAlignOffset() const
{
    return d->verticalAlignOffset;
}

qreal KoTextLayoutArea::addLine(QTextLine &line, FrameIterator *cursor, const QTextBlock &block, const KoParagraphStyle &style, KoTextBlockData &blockData, bool measureOnly)
{
    if (!measureOnly && block.textList() && block.layout()->lineCount() == 1) {
        Qt::Alignment alignment = style.alignment();
        if (d->isRtl && (alignment & Qt::AlignAbsolute) == 0) {
            if (alignment & Qt::AlignLeft) {
                alignment = Qt::AlignRight;
            } else if (alignment & Qt::AlignRight) {
                alignment = Qt::AlignLeft;
            }
        }
        alignment &= Qt::AlignRight | Qt::AlignLeft | Qt::AlignHCenter;

        // First line, lets check where the line ended up and adjust the positioning of the counter.
        qreal newX;
        if (alignment & Qt::AlignHCenter) {
            const qreal padding = (line.width() - line.naturalTextWidth()) / 2;
            newX = blockData.counterPosition().x() + (d->isRtl ? -padding : padding);
        } else if (alignment & Qt::AlignRight) {
            const qreal padding = line.width() - line.naturalTextWidth();
            newX = blockData.counterPosition().x() + (d->isRtl ? -padding : padding);
        } else {
            newX = blockData.counterPosition().x();
        }
        if (d->isRtl) {
            newX = line.x() + line.naturalTextWidth() + line.x() + d->indent - newX;
        }

        blockData.setCounterPosition(QPointF(newX, blockData.counterPosition().y()));
    }

    qreal height = 0;
    qreal breakHeight = 0.0;
    qreal ascent = 0.0;
    qreal descent = 0.0;
    // The largest font of the line, used to recognise formula-like lines that
    // mix big glyphs into smaller text.
    qreal tallestFont = 0.0;
    qreal lineBaseFont = 0.0;
    qreal smallestFont = 0.0;
    // Math is drawn with a font whose ascent and descent are taller than the
    // sentence's own font even at the same point size. Compressed line spacing
    // must leave room for it, or the expression overlaps the line above/below.
    bool hasMathFont = false;
    // calculateFontYStretch() divides the measured font height by the legacy
    // 1.16 leading factor, so the factor has to be restored here for every
    // font. Skipping it for stretches above one makes the line box 1/1.16 of
    // the font's real height and silently moves page breaks in long documents.
    bool needsLeading = true;
    const auto noteFont = [&](const QTextCharFormat &format) {
        const qreal pointSize = format.fontPointSize();
        if (lineBaseFont == 0.0)
            lineBaseFont = pointSize;
        if (pointSize > 0.0) {
            smallestFont = smallestFont > 0.0 ? qMin(smallestFont, pointSize) : pointSize;
        }
        tallestFont = qMax(tallestFont, pointSize);
        if (format.font().family().contains(QLatin1String("Math"), Qt::CaseInsensitive))
            hasMathFont = true;
    };
    const bool useFontProperties = style.value(KoParagraphStyle::LineSpacingFromFont).toBool();
    bool hasNonMathText = false;
    const auto noteNonMathText = [&](const QTextFragment &fragment, int lastCharPos) {
        if (!useFontProperties || hasNonMathText
            || fragment.charFormat().font().family().contains(QLatin1String("Math"), Qt::CaseInsensitive)) {
            return;
        }

        const int start = qMax(fragment.position(), block.position() + line.textStart());
        const int end = qMin(fragment.position() + fragment.length(), lastCharPos + 1);
        if (start < end) {
            hasNonMathText = !fragment.text().mid(start - fragment.position(), end - start).trimmed().isEmpty();
        }
    };

    const bool externalLeading = KoTextDocument(d->documentLayout->document()).addExternalLeading();
    const auto fontHeightStretch = [externalLeading](const QTextCharFormat &format) {
        const auto property = !externalLeading && format.hasProperty(KoCharacterStyle::FontYStretchWithoutLeading)
            ? KoCharacterStyle::FontYStretchWithoutLeading : KoCharacterStyle::FontYStretch;
        return format.hasProperty(property) ? format.property(property).toDouble() : 1.0;
    };

    auto fragmentIterator = cursor->fragmentIterator;
    if (fragmentIterator.atEnd()) { // no text in parag.
        qreal fontStretch = 1;
        QTextCharFormat charFormat = block.charFormat();
        if (style.hasProperty(KoParagraphStyle::EndCharStyle)) {
            QVariant v = style.value(KoParagraphStyle::EndCharStyle);
            QSharedPointer<KoCharacterStyle> endCharStyle = v.value<QSharedPointer<KoCharacterStyle>>();
            if (!endCharStyle.isNull()) {
                endCharStyle->applyStyle(charFormat);
                endCharStyle->ensureMinimalProperties(charFormat);
            }
        }

        if (useFontProperties) {
            // stretch line height to powerpoint size
            fontStretch = PresenterFontStretch;
        } else if (charFormat.hasProperty(KoCharacterStyle::FontYStretch)) {
            // Empty paragraphs have no text fragment to read the font stretch
            // from. Use the block's character format, otherwise a blank line
            // is 1.24x shorter than the text lines around it and the whole
            // page drifts upwards.
            fontStretch = fontHeightStretch(charFormat);
        }
        // An empty paragraph is still one text line: Word and LibreOffice give
        // it exactly the height of a line of the paragraph's font. So the same
        // leading decision as for a line with text has to be taken here.
        noteFont(charFormat);
        height = charFormat.fontPointSize() * fontStretch;
    } else {
        qreal fontStretch = 1;
        QTextFragment fragment = fragmentIterator.fragment();
        if (useFontProperties) {
            // stretch line height to powerpoint size
            fontStretch = PresenterFontStretch;
        } else if (fragment.charFormat().hasProperty(KoCharacterStyle::FontYStretch)) {
            // stretch line height to ms-word size
            fontStretch = fontHeightStretch(fragment.charFormat());
        }
        // read max font height
        noteFont(fragment.charFormat());
        height = qMax(height, fragment.charFormat().fontPointSize() * fontStretch);

        KoInlineObjectExtent pos = d->documentLayout->inlineObjectExtent(fragment);
        ascent = qMax(ascent, pos.m_ascent);
        descent = qMax(descent, pos.m_descent);

        bool lineBreak = false;
        int lastCharPos = block.position() + line.textStart() + line.textLength() - 1;
        int blockLastCharWithoutPreedit = line.textStart() + line.textLength() - 1;
        if (block.layout()->preeditAreaPosition() >= block.position() + line.textStart() && block.layout()->preeditAreaPosition() <= lastCharPos) {
            blockLastCharWithoutPreedit -= block.layout()->preeditAreaText().length();
        }
        if (block.text().at(blockLastCharWithoutPreedit) == QChar(0x2028)) {
            // Was a line with line-break
            if (line.textLength() != 1) { // unless empty line we should ignore the format of it
                --lastCharPos;
            }
            lineBreak = true;
        }
        noteNonMathText(fragment, lastCharPos);
        while (!(fragment.contains(lastCharPos))) {
            fragmentIterator++;
            if (fragmentIterator.atEnd()) {
                break;
            }
            fragment = fragmentIterator.fragment();
            noteNonMathText(fragment, lastCharPos);
            if (!d->documentLayout->changeTracker() || !d->documentLayout->changeTracker()->displayChanges()
                || !d->documentLayout->changeTracker()->containsInlineChanges(fragment.charFormat())
                || !d->documentLayout->changeTracker()->elementById(fragment.charFormat().property(KoCharacterStyle::ChangeTrackerId).toInt())
                || !d->documentLayout->changeTracker()->elementById(fragment.charFormat().property(KoCharacterStyle::ChangeTrackerId).toInt())->isEnabled()
                || (d->documentLayout->changeTracker()->elementById(fragment.charFormat().property(KoCharacterStyle::ChangeTrackerId).toInt())->getChangeType()
                    != KoGenChange::DeleteChange)
                || d->documentLayout->changeTracker()->displayChanges()) {
                qreal fontStretch = 1;
                if (useFontProperties) {
                    // stretch line height to powerpoint size
                    fontStretch = PresenterFontStretch;
                } else if (fragment.charFormat().hasProperty(KoCharacterStyle::FontYStretch)) {
                    // stretch line height to ms-word size
                    fontStretch = fontHeightStretch(fragment.charFormat());
                }
                // read max font height
                noteFont(fragment.charFormat());
                height = qMax(height, fragment.charFormat().fontPointSize() * fontStretch);

                KoInlineObjectExtent pos = d->documentLayout->inlineObjectExtent(fragment);
                ascent = qMax(ascent, pos.m_ascent);
                descent = qMax(descent, pos.m_descent);
            }
        }

        if (lineBreak) {
            // Was a line with line-break - the format of the line-break should not be
            // considered for the next line either. So we may have to advance the fragmentIterator.
            while (!fragmentIterator.atEnd() && lastCharPos > fragment.position() + fragment.length() - 1) {
                fragmentIterator++;
                fragment = fragmentIterator.fragment();
            }

            qreal breakAscent = ascent;
            qreal breakDescent = descent;
            breakHeight = height;

            int firstPos = block.position() + line.textStart() + line.textLength();

            // Was a line with line-break - the format of the line-break should not be
            // considered for the next line either. So we may have to advance the fragmentIterator.
            while (!fragmentIterator.atEnd() && firstPos > fragment.position() + fragment.length() - 1) {
                fragmentIterator++;
                if (!fragmentIterator.atEnd()) {
                    fragment = fragmentIterator.fragment();

                    // read max font height
                    breakHeight = qMax(breakHeight, fragment.charFormat().fontPointSize() * fontStretch);

                    KoInlineObjectExtent pos = d->documentLayout->inlineObjectExtent(fragment);
                    breakAscent = qMax(breakAscent, pos.m_ascent);
                    breakDescent = qMax(breakDescent, pos.m_descent);
                }
            }
            breakHeight = qMax(breakHeight, breakAscent + breakDescent);
        }
    }

    // The label is not part of the text fragments, but contributes to the
    // first line's height. Measure it on the same basis as the text: a fixed
    // multiplier makes even a label with the same font and size enlarge the
    // line, accumulating extra space in long lists.
    // Outline headings can belong to a list without displaying a label.
    // Their unused label format must not enlarge the visible heading text.
    if (block.textList() && line.textStart() == 0 && !blockData.counterText().isEmpty()) {
        const QTextCharFormat labelFormat = blockData.labelFormat();
        const qreal labelSize = labelFormat.fontPointSize();
        if (labelSize > 0.0) {
            const qreal labelStretch = useFontProperties ? PresenterFontStretch : fontHeightStretch(labelFormat);
            height = qMax(height, labelSize * labelStretch);
        }
    }

    // Inline shapes reserve their own extent. Paragraph line spacing applies
    // to the text metrics, not to the image height (otherwise a 1.5-line
    // paragraph adds half an image of blank space below an inline picture).
    const qreal inlineObjectHeight = ascent + descent;

    if (height < 0.01) {
        height = 12; // default size for uninitialized styles.
    }

    const qreal naturalHeight = height;
    // A uniformly oversized run is a presentation title, not ordinary body
    // copy. Its proportional line-height is anchored differently by
    // LibreOffice, so only this case gets the full leading correction below.
    const qreal paragraphFont = style.font().pointSizeF();
    const bool isOversizedTitleLine = lineBaseFont >= 30.0 && paragraphFont > 0.0
            && lineBaseFont > paragraphFont * 2.0
            && tallestFont <= lineBaseFont * 1.15;

    // Calculate adjustment to the height due to line height calculated by qt which shouldn't be
    // there in reality. We will just move the line
    qreal lineAdjust = 0.0;
    if (breakHeight > height) {
        lineAdjust = height - breakHeight;
    }

    // Adjust the line-height according to a probably defined fixed line height,
    // a proportional (percent) line-height and/or the line-spacing. Together
    // with the line-height we maybe also need to adjust the position of the
    // line. This is for example needed if the line needs to shrink in height
    // so the line-text stays on the baseline. If the line grows in height then
    // we don't need to do anything.
    if (d->dropCapsNChars <= 0) { // linespacing rules doesn't apply to drop caps
        qreal fixedLineHeight = style.value(KoParagraphStyle::FixedLineHeight).toDouble();
        if (fixedLineHeight != 0.0) {
            qreal prevHeight = height;
            height = fixedLineHeight;
            lineAdjust += height - prevHeight;
        } else {
            qreal lineSpacing = style.value(KoParagraphStyle::LineSpacing).toDouble();
            if (lineSpacing == 0.0) { // unset
                qreal percent = style.value(KoParagraphStyle::PercentLineHeight).toDouble();
                if (percent != 0) {
                    height *= percent / 100.0;
                }
                if (!useFontProperties && needsLeading) height *= 1.16; // default word-processing leading
                // A line that carries math keeps the height its glyphs really
                // occupy: math fonts have a taller ascent/descent than the
                // sentence font, and lines mixing in larger formula runs (like
                // big parentheses or operators) are taller still. Compressed
                // spacing must not squeeze those into the neighbouring text.
                // A uniformly oversized title is the exception: its whole run
                // is larger than the paragraph default, so comparing against
                // that default would wrongly cancel the proportional spacing.
                // Compare the fonts actually present on this line. A uniform
                // run overriding a smaller paragraph default already has its
                // measured height above; it is not a mixed-size formula.
                if (tallestFont > 0.0
                        && (hasMathFont || (!useFontProperties && smallestFont > 0.0 && tallestFont > smallestFont * 1.15))) {
                    height = qMax(height, tallestFont * 1.2);
                }
            }
            height += lineSpacing;
        }

        qreal minimum = style.minimumLineHeight();
        if (minimum > 0.0) {
            height = qMax(height, minimum);
        }
    } else {
        // for drop caps we just work with a basic linespacing for the dropped characters
        height *= 1.16;
    }
    if (style.value(KoParagraphStyle::FixedLineHeight).toDouble() == 0.0) {
        height = qMax(height, inlineObjectHeight);
    }
    const KoTextLayoutArea *root = this;
    while (root->d->parent) root = root->d->parent;
    if (const auto *area = dynamic_cast<const KoTextLayoutRootArea *>(root)) {
        const auto *shape = area->associatedShape();
        const auto *data = shape ? dynamic_cast<const KoTextShapeDataBase *>(shape->userData()) : nullptr;
        if (data && data->autofitLineSpacingReduction() > 0) {
            height *= 1.0 - qBound(0, data->autofitLineSpacingReduction(), 80000) / 100000.0;
            // Normal autofit also compresses line spacing. Keep the height
            // required by presentation math after that reduction is applied.
            if (useFontProperties && hasMathFont && style.value(KoParagraphStyle::FixedLineHeight).toDouble() == 0.0) {
                height = qMax(height, tallestFont * PresenterFontStretch);
            }
        }
    }
    // A compressed presentation title keeps its glyph baseline at the top of
    // the line box in LibreOffice. Move only oversized title lines by the full
    // removed leading; body lines already match the reference renderer.
    if (useFontProperties && style.value(KoParagraphStyle::FixedLineHeight).toDouble() == 0) {
        if (isOversizedTitleLine && height < naturalHeight) {
            lineAdjust += height - naturalHeight;
        } else {
            lineAdjust += (height - naturalHeight) / 2;
        }
        if (hasMathFont && !hasNonMathText) {
            // Give equations on their own line the same padding on both sides.
            const qreal equationPadding = tallestFont * 0.2;
            height += 2 * equationPadding;
            lineAdjust += equationPadding;

            const auto isEquationParagraph = [](const QTextBlock &paragraph) {
                bool hasMath = false;
                for (auto it = paragraph.begin(); !it.atEnd(); ++it) {
                    const auto fragment = it.fragment();
                    const QString text = fragment.text();
                    if (text.contains(QChar::LineSeparator)) {
                        return false;
                    }
                    if (text.trimmed().isEmpty()) {
                        continue;
                    }
                    if (!fragment.charFormat().font().family().contains(QLatin1String("Math"), Qt::CaseInsensitive)) {
                        return false;
                    }
                    hasMath = true;
                }
                return hasMath;
            };
            // Between consecutive equations the two pads accumulate. On the
            // first line, move its trailing pad to the prose-to-equation gap.
            if (line.textStart() == 0 && line.textLength() >= block.length() - 1
                && block.next().isValid() && isEquationParagraph(block.next())
                && (!block.previous().isValid() || !isEquationParagraph(block.previous()))) {
                lineAdjust += equationPadding;
            }
        }
    }

    if (measureOnly) {
        return height;
    }
    cursor->fragmentIterator = fragmentIterator;

    // rounding problems due to Qt-scribe internally using ints.
    // also used when line was moved down because of intersections with other shapes
    if (qAbs(d->y - line.y()) >= 0.126) {
        d->y = line.y();
    }

    if (lineAdjust) {
        // Adjust the position of the line itself.
        line.setPosition(QPointF(line.x(), line.y() + lineAdjust));

        // Adjust the position of the block-rect for this line which is used later
        // to proper clip the line while drawing. If we would not adjust it here
        // then we could end with text-lines being partly cutoff.
        if (lineAdjust < 0.0) {
            d->blockRects.last().moveTop(d->blockRects.last().top() + lineAdjust);
        }

        if (block.textList() && block.layout()->lineCount() == 1) {
            // If this is the first line in a list (aka the first line after the list-
            // item) then we also need to adjust the counter to match to the line again.
            blockData.setCounterPosition(QPointF(blockData.counterPosition().x(), blockData.counterPosition().y() + lineAdjust));
        }
    }

    return height;
}

void KoTextLayoutArea::setLayoutEnvironmentResctictions(bool isLayoutEnvironment, bool actsHorizontally)
{
    d->isLayoutEnvironment = isLayoutEnvironment;
    d->actsHorizontally = actsHorizontally;
}

QRectF KoTextLayoutArea::layoutEnvironmentRect() const
{
    QRectF rect(-5e10, -5e10, 10e10, 10e20); // large values that never really restrict anything

    if (d->parent) {
        rect = d->parent->layoutEnvironmentRect();
    }

    if (d->isLayoutEnvironment) {
        if (d->actsHorizontally) {
            rect.setLeft(left());
            rect.setRight(right());
        }
        rect.setTop(top());
        rect.setBottom(maximumAllowedBottom());
    }

    return rect;
}

QRectF KoTextLayoutArea::boundingRect() const
{
    return d->boundingRect;
}

qreal KoTextLayoutArea::maximumAllowedBottom() const
{
    return d->maximalAllowedBottom - d->footNotesHeight - d->preregisteredFootNotesHeight;
}

FrameIterator *KoTextLayoutArea::footNoteCursorToNext() const
{
    return d->footNoteCursorToNext;
}

KoInlineNote *KoTextLayoutArea::continuedNoteToNext() const
{
    return d->continuedNoteToNext;
}

int KoTextLayoutArea::footNoteAutoCount() const
{
    return d->footNoteAutoCount;
}

void KoTextLayoutArea::setFootNoteCountInDoc(int count)
{
    d->footNoteCountInDoc = count;
}

void KoTextLayoutArea::setFootNoteFromPrevious(FrameIterator *footNoteCursor, KoInlineNote *note)
{
    d->footNoteCursorFromPrevious = footNoteCursor;
    d->continuedNoteFromPrevious = note;
}

void KoTextLayoutArea::setNoWrap(qreal maximumAllowedWidth)
{
    d->maximumAllowedWidth = maximumAllowedWidth;
}

KoText::Direction KoTextLayoutArea::parentTextDirection() const
{
    Q_ASSERT(d->parent); // Root areas should overload this method
    return d->parent->parentTextDirection();
}

KoTextLayoutArea *KoTextLayoutArea::parent() const
{
    return d->parent;
}

KoTextDocumentLayout *KoTextLayoutArea::documentLayout() const
{
    return d->documentLayout;
}

void KoTextLayoutArea::setReferenceRect(qreal left, qreal right, qreal top, qreal maximumAllowedBottom)
{
    d->left = left;
    d->right = right;
    d->top = top;
    d->boundingRect = QRectF(left, top, right - left, 0.0);
    Q_ASSERT_X(d->boundingRect.top() <= d->boundingRect.bottom() && d->boundingRect.left() <= d->boundingRect.right(),
               __FUNCTION__,
               "Bounding-rect is not normalized");
    d->maximalAllowedBottom = maximumAllowedBottom;
}

QRectF KoTextLayoutArea::referenceRect() const
{
    return QRectF(d->left, d->top, d->right - d->left, d->bottom - d->top);
}

qreal KoTextLayoutArea::left() const
{
    return d->left;
}

qreal KoTextLayoutArea::right() const
{
    return d->right;
}

qreal KoTextLayoutArea::top() const
{
    return d->top;
}

qreal KoTextLayoutArea::bottom() const
{
    return d->bottom;
}

void KoTextLayoutArea::setBottom(qreal bottom)
{
    d->boundingRect.setBottom(bottom + qMax(qreal(0.0), d->verticalAlignOffset));
    Q_ASSERT_X(d->boundingRect.top() <= d->boundingRect.bottom(), __FUNCTION__, "Bounding-rect is not normalized");
    d->bottom = bottom;
}

void KoTextLayoutArea::findFootNotes(const QTextBlock &block, const QTextLine &line, qreal bottomOfText)
{
    if (d->documentLayout->inlineTextObjectManager() == nullptr) {
        return;
    }
    QString text = block.text();
    int pos = text.indexOf(QChar::ObjectReplacementCharacter, line.textStart());

    while (pos >= 0 && pos <= line.textStart() + line.textLength()) {
        QTextCursor c1(block);
        c1.setPosition(block.position() + pos);
        c1.setPosition(c1.position() + 1, QTextCursor::KeepAnchor);

        KoInlineNote *note = qobject_cast<KoInlineNote *>(d->documentLayout->inlineTextObjectManager()->inlineTextObject(c1));
        if (note && note->type() == KoInlineNote::Footnote) {
            preregisterFootNote(note, bottomOfText);
        }

        pos = text.indexOf(QChar::ObjectReplacementCharacter, pos + 1);
    }
}

qreal KoTextLayoutArea::preregisterFootNote(KoInlineNote *note, qreal bottomOfText)
{
    if (d->parent == nullptr) {
        // TODO to support footnotes at end of document this is
        // where we need to add some extra condition
        if (note->autoNumbering()) {
            KoOdfNotesConfiguration *notesConfig = d->documentLayout->styleManager()->notesConfiguration(KoOdfNotesConfiguration::Footnote);
            if (notesConfig->numberingScheme() == KoOdfNotesConfiguration::BeginAtDocument) {
                note->setAutoNumber(d->footNoteCountInDoc + (d->footNoteAutoCount++));
            } else if (notesConfig->numberingScheme() == KoOdfNotesConfiguration::BeginAtPage) {
                note->setAutoNumber(d->footNoteAutoCount++);
            }
        }

        if (maximumAllowedBottom() - bottomOfText > 0) {
            QTextFrame *subFrame = note->textFrame();
            d->footNoteCursorToNext = new FrameIterator(subFrame);
            KoTextLayoutNoteArea *footNoteArea = new KoTextLayoutNoteArea(note, this, d->documentLayout);

            d->preregisteredFootNoteFrames.append(subFrame);
            footNoteArea->setReferenceRect(left(), right(), 0, maximumAllowedBottom() - bottomOfText);
            bool contNotNeeded = footNoteArea->layout(d->footNoteCursorToNext);
            if (contNotNeeded) {
                delete d->footNoteCursorToNext;
                d->footNoteCursorToNext = nullptr;
                d->continuedNoteToNext = nullptr;
            } else {
                d->continuedNoteToNext = note;
                // layout again now it has set up a continuationObstruction
                delete d->footNoteCursorToNext;
                d->footNoteCursorToNext = new FrameIterator(subFrame);
                footNoteArea->setReferenceRect(left(), right(), 0, maximumAllowedBottom() - bottomOfText);
                footNoteArea->layout(d->footNoteCursorToNext);
                documentLayout()->setContinuationObstruction(nullptr); // remove it again
            }
            d->preregisteredFootNotesHeight += footNoteArea->bottom() - footNoteArea->top();
            d->preregisteredFootNoteAreas.append(footNoteArea);
            return footNoteArea->bottom() - footNoteArea->top();
        }
        return 0.0;
    }
    qreal h = d->parent->preregisterFootNote(note, bottomOfText);
    d->preregisteredFootNotesHeight += h;
    return h;
}

void KoTextLayoutArea::confirmFootNotes()
{
    d->footNotesHeight += d->preregisteredFootNotesHeight;
    d->footNoteAreas.append(d->preregisteredFootNoteAreas);
    d->footNoteFrames.append(d->preregisteredFootNoteFrames);
    d->preregisteredFootNotesHeight = 0;
    d->preregisteredFootNoteAreas.clear();
    d->preregisteredFootNoteFrames.clear();
    if (d->parent) {
        d->parent->confirmFootNotes();
    }
}

void KoTextLayoutArea::expandBoundingLeft(qreal x)
{
    d->boundingRect.setLeft(qMin(x, d->boundingRect.x()));
}

void KoTextLayoutArea::expandBoundingRight(qreal x)
{
    d->boundingRect.setRight(qMax(x, d->boundingRect.right()));
}

void KoTextLayoutArea::clearPreregisteredFootNotes()
{
    d->preregisteredFootNotesHeight = 0;
    d->preregisteredFootNoteAreas.clear();
    d->preregisteredFootNoteFrames.clear();
    if (d->parent) {
        d->parent->clearPreregisteredFootNotes();
    }
}

void KoTextLayoutArea::handleBordersAndSpacing(KoTextBlockData &blockData, QTextBlock *block, const KoParagraphStyle &formatStyle)
{
    QTextBlockFormat format = block->blockFormat();

    // The AddParaTableSpacingAtStart config-item is used to be able to optionally prevent that
    // defined fo:margin-top are applied to the first paragraph. If true then the fo:margin-top
    // is applied to all except the first paragraph. If false fo:margin-top is applied to all
    // paragraphs.
    bool paraTableSpacingAtStart = KoTextDocument(d->documentLayout->document()).paraTableSpacingAtStart();
    bool paddingExpandsBorders = false; // KoTextDocument(d->documentLayout->document()).paddingExpandsBorders();

    qreal topMargin = 0;
    if (paraTableSpacingAtStart || block->previous().isValid()) {
        topMargin = formatStyle.topMargin();
    }
    // Suppress space above a paragraph moved by automatic pagination. An
    // explicit break-before retains the paragraph's requested space above it
    // (for example a Word heading with pageBreakBefore). This only applies to the
    // top level text flow, and only to a continuation from an earlier block,
    // so a document's own first paragraph still follows
    // AddParaTableSpacingAtStart and a table cell keeps its own top spacing.
    if (!d->parent && virginPage() && block->previous().isValid()
        && formatStyle.breakBefore() != KoText::PageBreak && formatStyle.breakBefore() != KoText::ColumnBreak) {
        topMargin = 0;
    }
    const QTextBlock previousBlock = block->previous();
    if (formatStyle.value(KoParagraphStyle::ContextualSpacing).toBool() && sameParagraphStyleContext(*block, previousBlock)) {
        topMargin = 0;
    }
    qreal spacing = qMax(d->bottomSpacing, topMargin);
    qreal dx = 0.0;
    qreal x = d->x;
    qreal width = d->width;
    if (d->indent < 0) {
        x += d->indent;
        width -= d->indent;
    }
    if (blockData.hasCounterData() && blockData.counterPosition().x() < x) {
        width += x - blockData.counterPosition().x();
        x = blockData.counterPosition().x();
    }

    KoTextBlockBorderData border(QRectF(x, d->y, width, 1));
    border.setEdge(border.Left,
                   format,
                   KoParagraphStyle::LeftBorderStyle,
                   KoParagraphStyle::LeftBorderWidth,
                   KoParagraphStyle::LeftBorderColor,
                   KoParagraphStyle::LeftBorderSpacing,
                   KoParagraphStyle::LeftInnerBorderWidth);
    border.setEdge(border.Right,
                   format,
                   KoParagraphStyle::RightBorderStyle,
                   KoParagraphStyle::RightBorderWidth,
                   KoParagraphStyle::RightBorderColor,
                   KoParagraphStyle::RightBorderSpacing,
                   KoParagraphStyle::RightInnerBorderWidth);
    border.setEdge(border.Top,
                   format,
                   KoParagraphStyle::TopBorderStyle,
                   KoParagraphStyle::TopBorderWidth,
                   KoParagraphStyle::TopBorderColor,
                   KoParagraphStyle::TopBorderSpacing,
                   KoParagraphStyle::TopInnerBorderWidth);
    border.setEdge(border.Bottom,
                   format,
                   KoParagraphStyle::BottomBorderStyle,
                   KoParagraphStyle::BottomBorderWidth,
                   KoParagraphStyle::BottomBorderColor,
                   KoParagraphStyle::BottomBorderSpacing,
                   KoParagraphStyle::BottomInnerBorderWidth);
    border.setMergeWithNext(formatStyle.joinBorder());

    if (border.hasBorders()) {
        // check if we can merge with the previous parags border.
        if (d->prevBorder && d->prevBorder->equals(border)) {
            blockData.setBorder(d->prevBorder);
            // Merged mean we don't have inserts inbetween the blocks
            d->anchoringParagraphTop = d->y;
            if (d->bottomSpacing + topMargin) {
                d->anchoringParagraphTop += spacing * d->bottomSpacing / (d->bottomSpacing + topMargin);
            }
            if (!d->blockRects.isEmpty()) {
                d->blockRects.last().setBottom(d->anchoringParagraphTop);
            }
            d->anchoringParagraphTop = d->y;
            d->y += spacing;
            d->blockRects.append(QRectF(x, d->anchoringParagraphTop, width, 1.0));
        } else {
            // can't merge; then these are our new borders.
            KoTextBlockBorderData *newBorder = new KoTextBlockBorderData(border);
            blockData.setBorder(newBorder);
            if (d->prevBorder) {
                d->y += d->prevBorderPadding;
                d->y += d->prevBorder->inset(KoTextBlockBorderData::Bottom);
            }
            if (!d->blockRects.isEmpty()) {
                d->blockRects.last().setBottom(d->y);
            }
            d->anchoringParagraphTop = d->y;
            if (d->bottomSpacing + topMargin) {
                d->anchoringParagraphTop += spacing * d->bottomSpacing / (d->bottomSpacing + topMargin);
            }
            d->y += spacing;
            if (paddingExpandsBorders) {
                d->blockRects.append(
                    QRectF(x - format.doubleProperty(KoParagraphStyle::LeftPadding),
                           d->y,
                           width + format.doubleProperty(KoParagraphStyle::LeftPadding) + format.doubleProperty(KoParagraphStyle::RightPadding),
                           1.0));
            } else {
                d->blockRects.append(QRectF(x, d->y, width, 1.0));
            }
            d->y += newBorder->inset(KoTextBlockBorderData::Top);
            d->y += format.doubleProperty(KoParagraphStyle::TopPadding);
        }

        // finally, horizontal components of the borders
        dx = border.inset(KoTextBlockBorderData::Left);
        d->x += dx;
        d->width -= border.inset(KoTextBlockBorderData::Left);
        d->width -= border.inset(KoTextBlockBorderData::Right);
    } else { // this parag has no border.
        if (d->prevBorder) {
            d->y += d->prevBorderPadding;
            d->y += d->prevBorder->inset(KoTextBlockBorderData::Bottom);
        }
        blockData.setBorder(nullptr); // remove an old one, if there was one.
        if (!d->blockRects.isEmpty()) {
            d->blockRects.last().setBottom(d->y);
        }
        d->anchoringParagraphTop = d->y;
        if (d->bottomSpacing + topMargin) {
            d->anchoringParagraphTop += spacing * d->bottomSpacing / (d->bottomSpacing + topMargin);
        }
        d->y += spacing;
        d->blockRects.append(QRectF(x, d->y, width, 1.0));
    }
    if (!paddingExpandsBorders) {
        // add padding inside the border
        dx += format.doubleProperty(KoParagraphStyle::LeftPadding);
        d->x += format.doubleProperty(KoParagraphStyle::LeftPadding);
        d->width -= format.doubleProperty(KoParagraphStyle::LeftPadding);
        d->width -= format.doubleProperty(KoParagraphStyle::RightPadding);
    }
    if (block->layout()->lineCount() == 1 && blockData.hasCounterData()) {
        blockData.setCounterPosition(QPointF(blockData.counterPosition().x() + dx, d->y));
    }
    d->prevBorder = blockData.border();
    d->prevBorderPadding = format.doubleProperty(KoParagraphStyle::BottomPadding);
    d->anchoringParagraphContentTop = d->y;
}
