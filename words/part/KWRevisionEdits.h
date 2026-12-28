// SPDX-FileCopyrightText: 2001 David Faure <faure@kde.org>
// SPDX-FileCopyrightText: 2005-2007, 2009, 2010 Thomas Zander <zander@kde.org>
// SPDX-FileCopyrightText: 2010-2011 Boudewijn Rempt <boud@kogmbh.com>
// SPDX-License-Identifier: LGPL-2.0-or-later
#pragma once

#include "KWDocument.h"
#include "frames/KWTextFrameSet.h"
#include <KoChangeTracker.h>
#include <KoChangeTrackerElement.h>
#include <KoCharacterStyle.h>
#include <KoTableCellStyle.h>
#include <KoTableStyle.h>
#include <KoTextDocument.h>
#include <KoTextEditor.h>
#include <QPointer>
#include <QSet>
#include <QTextDocumentFragment>
#include <QTextTable>
#include <algorithm>
#include <functional>
#include <utility>
#include <kundo2stack.h>

namespace WordsRevisionEdits
{
inline bool resolveAllTextRevisions(KWDocument *m_document, bool accept)
{
    if (!m_document->isReadWrite()) {
        return false;
    }
    struct Run {
        int start;
        int end;
        QTextCharFormat format;
        QTextDocumentFragment restored;
        bool remove;
    };
    struct Story {
        KoTextEditor *editor;
        QList<Run> edits;
        QList<std::function<void()>> structuralEdits;
        QList<QTextCursor> deletedRows;
    };
    QList<Story> stories;
    QHash<KoChangeTracker *, QSet<int>> revisions;
    QSet<QTextDocument *> scanned;
    for (auto *frame : m_document->frameSets()) {
        auto *textFrame = qobject_cast<KWTextFrameSet *>(frame);
        auto *document = textFrame ? textFrame->document() : nullptr;
        if (!document || scanned.contains(document)) {
            continue;
        }
        scanned.insert(document);
        const KoTextDocument text(document);
        auto *tracker = text.changeTracker();
        if (!tracker) {
            continue;
        }

        Story story{text.textEditor(), {}, {}, {}};
        auto &ids = revisions[tracker];
        QSet<QTextTable *> processedTables;
        QSet<int> processedCells;
        const auto resolveFormat = [&](QTextFormat &format) {
            const int id = format.intProperty(KoCharacterStyle::ChangeTrackerId);
            auto *revision = tracker->elementById(id);
            if (!revision || !revision->isValid() || revision->getChangeType() != KoGenChange::FormatChange
                || tracker->parent(id)) {
                return false;
            }
            if (!accept) {
                const auto previous = revision->getPrevFormat();
                if (!previous.isValid() || previous.type() != format.type()) {
                    return false;
                }
                format = previous;
            }
            format.clearProperty(KoCharacterStyle::ChangeTrackerId);
            if (!revision->acceptedRejected()) {
                ids.insert(tracker->isDuplicateChangeId(id) ? tracker->originalChangeId(id) : id);
            }
            return true;
        };
        for (auto block = document->begin(); block.isValid(); block = block.next()) {
            const QTextCursor blockCursor(block);
            auto *table = blockCursor.currentTable();
            const auto cell = table ? table->cellAt(blockCursor) : QTextTableCell();
            const bool protectedContent = table && (table->format().boolProperty(KoTableStyle::TableIsProtected)
                || cell.format().boolProperty(KoTableCellStyle::CellIsProtected));
            QTextFormat blockFormat = block.blockFormat();
            QTextFormat markFormat = block.charFormat();
            if (blockFormat.intProperty(KoCharacterStyle::ChangeTrackerId)) {
                if (protectedContent || !resolveFormat(blockFormat)) {
                    return false;
                }
                story.structuralEdits.append([block, blockFormat] {
                    QTextCursor(block).setBlockFormat(blockFormat.toBlockFormat());
                });
            }
            if (markFormat.intProperty(KoCharacterStyle::ChangeTrackerId)) {
                if (protectedContent || !resolveFormat(markFormat)) {
                    return false;
                }
                story.structuralEdits.append([block, markFormat] {
                    QTextCursor(block).setBlockCharFormat(markFormat.toCharFormat());
                });
            }
            if (table && !processedTables.contains(table)) {
                processedTables.insert(table);
                int rowsToDelete = 0;
                for (int row = table->rows() - 1; row >= 0; --row) {
                    const auto anchor = table->cellAt(row, 0);
                    const auto revision = anchor.format().property(KoTableCellStyle::ImportedRowRevision).toMap();
                    if (anchor.row() != row || revision.isEmpty()) {
                        continue;
                    }
                    if (table->format().boolProperty(KoTableStyle::TableIsProtected)) {
                        return false;
                    }
                    const bool inserted = revision.value(QStringLiteral("type")).toString() == QLatin1String("ins");
                    if (accept != inserted) {
                        for (int column = 0; column < table->columns(); ++column) {
                            const auto rowCell = table->cellAt(row, column);
                            if (rowCell.rowSpan() != 1 || rowCell.format().boolProperty(KoTableCellStyle::CellIsProtected)) {
                                return false;
                            }
                            for (auto item = rowCell.begin(); !item.atEnd(); ++item) {
                                if (item.currentFrame()) {
                                    return false;
                                }
                            }
                        }
                        story.deletedRows.append(anchor.firstCursorPosition());
                        ++rowsToDelete;
                    } else {
                        story.structuralEdits.append([target = anchor]() mutable {
                            auto format = target.format();
                            format.clearProperty(KoTableCellStyle::ImportedRowRevision);
                            target.setFormat(format);
                        });
                    }
                }
                if (rowsToDelete == table->rows()) {
                    return false;
                }
                QTextFormat format = table->format();
                if (format.intProperty(KoCharacterStyle::ChangeTrackerId)) {
                    if (protectedContent || !resolveFormat(format)) {
                        return false;
                    }
                    story.structuralEdits.append([table, format] { table->setFormat(format.toTableFormat()); });
                }
            }
            if (cell.isValid() && !processedCells.contains(cell.firstPosition())) {
                processedCells.insert(cell.firstPosition());
                QTextFormat format = cell.format();
                if (format.intProperty(KoCharacterStyle::ChangeTrackerId)) {
                    if (protectedContent || !resolveFormat(format)) {
                        return false;
                    }
                    story.structuralEdits.append([target = cell, format]() mutable { target.setFormat(format.toCharFormat()); });
                }
            }
            for (auto it = block.begin(); !it.atEnd(); ++it) {
                const auto fragment = it.fragment();
                if (!fragment.isValid()) {
                    continue;
                }
                auto format = fragment.charFormat();
                const int changeId = format.intProperty(KoCharacterStyle::ChangeTrackerId);
                if (!changeId) {
                    continue;
                }
                auto *revision = tracker->elementById(changeId);
                if (!revision || !revision->isValid() || !story.editor || protectedContent
                    || fragment.text().contains(QChar::ObjectReplacementCharacter)) {
                    return false;
                }
                if (revision->acceptedRejected()) {
                    continue;
                }
                const auto type = revision->getChangeType();
                bool discardedByParent = false;
                QSet<int> chain{changeId};
                for (int parentId = tracker->parent(changeId); parentId; parentId = tracker->parent(parentId)) {
                    const auto *parent = tracker->elementById(parentId);
                    if (!parent || !parent->isValid() || chain.contains(parentId)
                        || parent->getChangeType() != KoGenChange::InsertChange) {
                        return false;
                    }
                    chain.insert(parentId);
                    discardedByParent = !accept;
                }
                const bool marker = format.boolProperty(KoCharacterStyle::ImportedDeletionMarker);
                QTextDocumentFragment payload;
                if (!accept && marker && !discardedByParent) {
                    if (!revision->hasDeleteData()) {
                        return false;
                    }
                    payload = revision->getDeleteData();
                }
                if (type == KoGenChange::FormatChange && !accept && !discardedByParent) {
                    const auto before = revision->getPrevFormat();
                    if (!before.isCharFormat()) {
                        return false;
                    }
                    format = before.toCharFormat();
                } else if (type != KoGenChange::InsertChange && type != KoGenChange::DeleteChange && type != KoGenChange::FormatChange) {
                    return false;
                }
                format.clearProperty(KoCharacterStyle::ChangeTrackerId);
                format.clearProperty(KoCharacterStyle::ImportedDeletionMarker);
                const bool remove = discardedByParent || marker || (accept && type == KoGenChange::DeleteChange) || (!accept && type == KoGenChange::InsertChange);
                story.edits.append({fragment.position(), fragment.position() + fragment.length(), format, payload, remove});
                for (const int id : std::as_const(chain)) {
                    ids.insert(tracker->isDuplicateChangeId(id) ? tracker->originalChangeId(id) : id);
                }
            }
        }
        if (!story.edits.isEmpty() || !story.structuralEdits.isEmpty() || !story.deletedRows.isEmpty()) {
            if (!story.editor || story.editor->isEditProtected(false)) {
                return false;
            }
            stories.append(std::move(story));
        }
    }

    auto *stack = m_document->undoStack();
    if (!stack || revisions.isEmpty()) {
        return false;
    }
    if (stories.isEmpty() && std::none_of(revisions.keyBegin(), revisions.keyEnd(), [](const KoChangeTracker *tracker) {
            return tracker->recordChanges();
        })) {
        return true;
    }
    class TrackingStateCommand : public KUndo2Command
    {
    public:
        TrackingStateCommand(KoChangeTracker *tracker, const QSet<int> &revisions)
            : KUndo2Command(kundo2_i18n("Resolve Revision State"))
            , m_tracker(tracker)
            , m_revisions(revisions)
            , m_recording(tracker->recordChanges())
        {
        }
        void redo() override { apply(true); }
        void undo() override { apply(false); }

    private:
        void apply(bool resolved)
        {
            if (!m_tracker) {
                return;
            }
            m_tracker->setRecordChanges(resolved ? false : m_recording);
            for (const int id : m_revisions) {
                if (m_tracker->elementById(id)) {
                    m_tracker->acceptRejectChange(id, resolved);
                }
            }
        }
        const QPointer<KoChangeTracker> m_tracker;
        const QSet<int> m_revisions;
        const bool m_recording;
    };

    stack->beginMacro(accept ? kundo2_i18n("Accept All Revisions and Stop Tracking") : kundo2_i18n("Reject All Revisions and Stop Tracking"));
    for (auto it = revisions.cbegin(); it != revisions.cend(); ++it) {
        if (!it.value().isEmpty() || it.key()->recordChanges()) {
            stack->push(new TrackingStateCommand(it.key(), it.value()));
        }
    }
    for (const auto &story : std::as_const(stories)) {
        const auto title = kundo2_i18n("Apply Revision Edits");
        story.editor->beginEditBlock(title);
        QTextCursor cursor(story.editor->document());
        cursor.beginEditBlock();
        for (const auto &edit : story.structuralEdits) {
            edit();
        }
        for (auto it = story.edits.crbegin(); it != story.edits.crend(); ++it) {
            cursor.setPosition(it->start);
            cursor.setPosition(it->end, QTextCursor::KeepAnchor);
            if (it->remove) {
                cursor.removeSelectedText();
                if (!it->restored.isEmpty()) {
                    cursor.insertFragment(it->restored);
                }
            } else {
                cursor.setCharFormat(it->format);
            }
        }
        cursor.endEditBlock();
        story.editor->endEditBlock();
        if (!story.deletedRows.isEmpty()) {
            const QTextCursor originalCaret = story.editor->constCursor();
            for (const auto &row : story.deletedRows) {
                story.editor->setPosition(row.position());
                story.editor->deleteTableRow();
            }
            story.editor->setPosition(originalCaret.anchor());
            story.editor->setPosition(originalCaret.position(), QTextCursor::KeepAnchor);
        }
    }
    stack->endMacro();
    m_document->relayout();
    return true;
}
}
