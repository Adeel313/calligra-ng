// SPDX-License-Identifier: LGPL-2.0-or-later
#pragma once

#include "KoTextDocument.h"
#include "KoTextEditor.h"
#include "KoTextRangeManager.h"
#include "changetracker/KoChangeTracker.h"
#include "styles/KoParagraphStyle.h"
#include "styles/KoTableCellStyle.h"
#include "styles/KoTableColumnStyle.h"
#include "styles/KoTableRowStyle.h"
#include "KoTableColumnAndRowStyleManager.h"
#include "styles/KoTableStyle.h"
#include <QSet>
#include <QTextDocumentFragment>
#include <QTextTable>
#include <utility>

namespace KoTableEdits
{
inline bool setAutoFit(KoTextEditor *editor, bool window)
{
    auto *table = editor ? editor->constCursor().currentTable() : nullptr;
    if (!table || editor->isEditProtected() || table->format().boolProperty(KoTableStyle::TableIsProtected)) {
        return false;
    }
    const auto before = table->format();
    auto after = before;
    after.setProperty(KoTableStyle::AutoFitMode, window ? KoTableStyle::AutoFitWindow : KoTableStyle::AutoFitContents);
    after.setWidth(window ? QTextLength(QTextLength::PercentageLength, 100) : QTextLength());
    if (before == after) {
        return true;
    }
    editor->beginEditBlock(window ? kundo2_i18n("AutoFit Table to Window") : kundo2_i18n("AutoFit Table to Contents"));
    table->setFormat(after);
    editor->endEditBlock();
    return true;
}

inline bool splitAtRow(KoTextEditor *editor, int row)
{
    if (!editor || editor->hasSelection() || editor->isEditProtected()) {
        return false;
    }
    auto *document = editor->document();
    QTextCursor cursor(document);
    cursor.setPosition(editor->position());
    auto *table = cursor.currentTable();
    if (!table || table->parentFrame() != document->rootFrame() || table->format().boolProperty(KoTableStyle::TablePageAnchored)
        || table->format().boolProperty(KoTableStyle::TableIsProtected)) {
        return false;
    }
    const auto *changeTracker = KoTextDocument(document).changeTracker();
    const int splitRow = row > 0 ? row - 1 : table->cellAt(cursor).row();
    const int rowCount = table->rows();
    const int columnCount = table->columns();
    if (splitRow < 1 || splitRow >= rowCount || (changeTracker && changeTracker->recordChanges())) {
        return false;
    }

    const int movedStart = table->cellAt(splitRow, 0).firstPosition();
    if (auto *ranges = KoTextDocument(document).textRangeManager()) {
        if (!ranges->textRangesChangingWithin(document, movedStart, table->lastPosition(), 0, document->characterCount()).isEmpty()) {
            return false;
        }
    }

    struct Cell {
        int row;
        int column;
        int rowSpan;
        int columnSpan;
        QTextCharFormat format;
        QTextBlockFormat firstBlock;
        QTextDocumentFragment contents;
    };
    QList<Cell> cells;
    for (int r = 0; r < rowCount; ++r) {
        for (int c = 0; c < columnCount; ++c) {
            const auto source = table->cellAt(r, c);
            if (source.row() != r || source.column() != c) {
                continue;
            }
            if (r < splitRow) {
                if (r + source.rowSpan() > splitRow) {
                    return false;
                }
                continue;
            }
            if (source.format().boolProperty(KoTableCellStyle::CellIsProtected)) {
                return false;
            }
            QTextCursor contents = source.firstCursorPosition();
            contents.setPosition(source.lastPosition(), QTextCursor::KeepAnchor);
            if (contents.selectedText().contains(QChar::ObjectReplacementCharacter)
                || contents.selectedText().contains(QChar(0xfdd0)) || contents.selectedText().contains(QChar(0xfdd1))) {
                return false;
            }
            for (auto block = source.firstCursorPosition().block(); block.isValid() && block.position() <= source.lastPosition(); block = block.next()) {
                if (QTextCursor(block).currentTable() != table || block.blockFormat().hasProperty(KoParagraphStyle::GeneratedDocument)) {
                    return false;
                }
            }
            cells.append({r - splitRow, c, source.rowSpan(), source.columnSpan(), source.format(),
                          source.firstCursorPosition().blockFormat(), QTextDocumentFragment(contents)});
        }
    }

    QTextTableFormat topFormat = table->format();
    QTextTableFormat bottomFormat = topFormat;
    const auto styles = topFormat.property(KoTableStyle::ColumnAndRowStyleManager).value<KoTableColumnAndRowStyleManager>();
    KoTableColumnAndRowStyleManager topStyles;
    KoTableColumnAndRowStyleManager bottomStyles;
    for (int c = 0; c < columnCount; ++c) {
        topStyles.setColumnStyle(c, styles.columnStyle(c));
        bottomStyles.setColumnStyle(c, styles.columnStyle(c));
        topStyles.setDefaultColumnCellStyle(c, styles.defaultColumnCellStyle(c));
        bottomStyles.setDefaultColumnCellStyle(c, styles.defaultColumnCellStyle(c));
    }
    for (int r = 0; r < rowCount; ++r) {
        auto &destination = r < splitRow ? topStyles : bottomStyles;
        const int index = r < splitRow ? r : r - splitRow;
        destination.setRowStyle(index, styles.rowStyle(r));
        destination.setDefaultRowCellStyle(index, styles.defaultRowCellStyle(r));
    }
    topFormat.setProperty(KoTableStyle::ColumnAndRowStyleManager, QVariant::fromValue(topStyles));
    bottomFormat.setProperty(KoTableStyle::ColumnAndRowStyleManager, QVariant::fromValue(bottomStyles));
    const int headerRows = qMax(topFormat.headerRowCount(), topFormat.intProperty(KoTableStyle::NumberHeadingRows));
    topFormat.setHeaderRowCount(qMin(headerRows, splitRow));
    bottomFormat.setHeaderRowCount(qMax(0, headerRows - splitRow));
    topFormat.setProperty(KoTableStyle::NumberHeadingRows, topFormat.headerRowCount());
    bottomFormat.setProperty(KoTableStyle::NumberHeadingRows, bottomFormat.headerRowCount());
    topFormat.clearProperty(KoTableStyle::BreakAfter);
    bottomFormat.clearProperty(KoTableStyle::BreakBefore);
    bottomFormat.clearProperty(KoTableStyle::PageNumber);
    bottomFormat.clearProperty(KoTableStyle::MasterPageName);
    bottomFormat.clearProperty(KoTableStyle::TableOffsetX);
    bottomFormat.clearProperty(KoTableStyle::TableOffsetY);

    editor->beginEditBlock(kundo2_i18n("Split Table"));
    cursor.setPosition(table->lastPosition() + 1);
    const auto followingBlock = cursor.blockFormat();
    const auto followingCharacters = cursor.blockCharFormat();
    QTextBlockFormat separator;
    separator.setProperty(KoParagraphStyle::DocxPlainEmptyParagraph, true);
    cursor.setBlockFormat(separator);
    cursor.setBlockCharFormat(QTextCharFormat());
    cursor.insertBlock(followingBlock, followingCharacters);
    auto *second = cursor.insertTable(rowCount - splitRow, columnCount, bottomFormat);
    // Keep the separator as the only visible paragraph between the tables.
    QTextBlockFormat hidden;
    hidden.setProperty(KoParagraphStyle::HiddenByTable, true);
    QTextCursor(second->firstCursorPosition().block().previous()).setBlockFormat(hidden);
    cursor.setPosition(second->lastPosition() + 1);
    cursor.setBlockFormat(followingBlock);
    cursor.setBlockCharFormat(followingCharacters);
    for (const auto &cell : std::as_const(cells)) {
        if (cell.rowSpan > 1 || cell.columnSpan > 1) {
            second->mergeCells(cell.row, cell.column, cell.rowSpan, cell.columnSpan);
        }
    }
    for (const auto &cell : std::as_const(cells)) {
        auto destination = second->cellAt(cell.row, cell.column);
        destination.setFormat(cell.format);
        auto insertion = destination.firstCursorPosition();
        insertion.setBlockFormat(cell.firstBlock);
        insertion.insertFragment(cell.contents);
    }
    table->removeRows(splitRow, rowCount - splitRow);
    table->setFormat(topFormat);
    editor->endEditBlock();
    editor->setPosition(second->firstPosition());
    return true;
}

inline bool distribute(KoTextEditor *editor, QTextTable *table, bool distributeColumns)
{
    if (!table || editor->isEditProtected() || table->format().boolProperty(KoTableStyle::TableIsProtected)) {
        return false;
    }
    const auto styles = KoTableColumnAndRowStyleManager::getManager(table);
    const int count = distributeColumns ? table->columns() : table->rows();
    if (distributeColumns) {
        auto format = table->format();
        const bool window = format.intProperty(KoTableStyle::AutoFitMode) == KoTableStyle::AutoFitWindow;
        qreal fixedWidth = 0;
        bool allFixed = true;
        for (int column = 0; column < count; ++column) {
            const auto width = styles.columnStyle(column).columnWidth();
            fixedWidth += qMax<qreal>(0, width);
            allFixed = allFixed && width > 0;
        }
        // A window-fit or relative-width table needs equal weights, even when its grid has no fixed widths.
        const bool relative = window || !allFixed;
        KoTableColumnAndRowStyleManager equalStyles;
        for (int column = 0; column < count; ++column) {
            auto style = styles.columnStyle(column);
            style.setColumnWidth(relative ? 0 : fixedWidth / count);
            style.setRelativeColumnWidth(relative ? 1 : 0);
            style.setOptimalColumnWidth(false);
            equalStyles.setColumnStyle(column, style);
            equalStyles.setDefaultColumnCellStyle(column, styles.defaultColumnCellStyle(column));
        }
        for (int row = 0; row < table->rows(); ++row) {
            equalStyles.setRowStyle(row, styles.rowStyle(row));
            equalStyles.setDefaultRowCellStyle(row, styles.defaultRowCellStyle(row));
        }
        format.setProperty(KoTableStyle::ColumnAndRowStyleManager, QVariant::fromValue(equalStyles));
        editor->beginEditBlock(kundo2_i18n("Distribute Table Columns"));
        table->setFormat(format);
        editor->endEditBlock();
        return true;
    }
    qreal total = 0;
    for (int band = 0; band < count; ++band) {
        const auto row = styles.rowStyle(band);
        const qreal size = qMax(row.rowHeight(), row.minimumRowHeight());
        if (size <= 0) {
            return false;
        }
        total += size;
    }
    auto *command = editor->beginEditBlock(kundo2_i18n("Distribute Table Rows"));
    for (int band = 0; band < count; ++band) {
        editor->adjustTableRowHeight(table, band, total / count, command);
    }
    editor->endEditBlock();
    return true;
}

inline int alignCells(KoTextEditor *editor, QTextTable *table, int firstRow, int firstColumn, int rowCount, int columnCount,
                      Qt::Alignment vertical, Qt::Alignment alignment)
{
    if (!table || editor->isEditProtected() || table->format().boolProperty(KoTableStyle::TableIsProtected)
        || firstRow < 0 || firstColumn < 0 || rowCount <= 0 || columnCount <= 0
        || rowCount > table->rows() - firstRow || columnCount > table->columns() - firstColumn) {
        return 0;
    }
    for (int row = firstRow; row < firstRow + rowCount; ++row) {
        for (int column = firstColumn; column < firstColumn + columnCount; ++column) {
            if (table->cellAt(row, column).format().boolProperty(KoTableCellStyle::CellIsProtected)) {
                return 0;
            }
        }
    }
    KoTableCellStyle cellStyle;
    cellStyle.setAlignment(vertical);
    editor->beginEditBlock(kundo2_i18n("Align Table Cells"));
    QSet<int> visited;
    for (int row = firstRow; row < firstRow + rowCount; ++row) {
        for (int column = firstColumn; column < firstColumn + columnCount; ++column) {
            auto cell = table->cellAt(row, column);
            if (!cell.isValid() || visited.contains(cell.firstPosition())) {
                continue;
            }
            visited.insert(cell.firstPosition());
            auto format = cell.format().toTableCellFormat();
            cellStyle.applyStyle(format);
            cell.setFormat(format);
            for (auto block = editor->document()->findBlock(cell.firstPosition());
                 block.isValid() && block.position() <= cell.lastPosition(); block = block.next()) {
                QTextCursor blockCursor(block);
                if (blockCursor.currentTable() == table) {
                    QTextBlockFormat paragraph;
                    paragraph.setAlignment(alignment);
                    blockCursor.mergeBlockFormat(paragraph);
                }
            }
        }
    }
    editor->endEditBlock();
    return visited.size();
}
} // namespace KoTableEdits
