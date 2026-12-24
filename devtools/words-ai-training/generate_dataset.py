#!/usr/bin/env python3
"""Generate deterministic synthetic supervision for the Words action router."""

import argparse
import json
import random
import re
from collections import Counter
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
DOCKERS = ROOT / "words" / "part" / "dockers"
TARGETS = (
    "", "cursor", "selection", "first_line", "first_paragraph", "last_paragraph",
    "selected_paragraphs", "document", "before_picture", "after_picture",
)
DESTRUCTIVE = {
    "delete_text", "delete_numbered_paragraph", "delete_first_paragraphs",
    "remove_literal", "delete_row", "delete_column",
}
DELETION_WORDS = re.compile(
    r"\b(?:delete|remove|erase|drop|cut|clear|discard|strip|wipe|get\s+rid\s+of|take\s+out)\b",
    re.IGNORECASE,
)
QUOTED = re.compile(r'"[^"]*"|“[^”]*”')


def production_contract():
    router = (DOCKERS / "KWAiAssistantDocker.cpp").read_text(encoding="utf-8")
    handlers = (DOCKERS / "KWAiDocumentActions.cpp").read_text(encoding="utf-8")
    start = router.index('QStringLiteral("Classify one Calligra Words operation.')
    end = router.index(".arg(selectionContext)", start)
    system = "".join(json.loads(token) for token in re.findall(r'"(?:[^"\\]|\\.)*"', router[start:end]))

    def literals(source):
        return re.findall(r'QStringLiteral\("([a-z_]+)"\)', source)

    def operation_list(name):
        match = re.search(r"const QStringList " + name + r"\s*\{(.*?)\};", handlers, re.S)
        return literals(match.group(1))

    text_operations = re.search(r"const QHash<QString, QString> textOperations\s*\{(.*?)\};", handlers, re.S)
    text_actions = sorted(literals(text_operations.group(1))[::2])
    base = ["insert_image", "rephrase_text", "answer_question", "clarify"]
    ordinary = text_actions + operation_list("formattingOperations") + operation_list("editorOperations")
    ordinary += ["insert_table", "delete_numbered_paragraph", "delete_first_paragraphs"]
    return system, base, ordinary, operation_list("tableOperations")


def available_actions(contract, prompt, selected=False, table=False):
    _, base, ordinary, table_actions = contract
    actions = base + (["rephrase_selection"] if selected else []) + ordinary + (table_actions if table else [])
    if not DELETION_WORDS.search(QUOTED.sub("", prompt)):
        actions = [action for action in actions if action not in DESTRUCTIVE]
    return actions


class Dataset:
    def __init__(self, contract):
        self.contract = contract
        self.rows = {"train": [], "validation": [], "test": [], "smoke": []}
        self.prompts = {}

    def add(self, split, family, prompt, action, target="", text="", *, selected=False, table=False):
        key = (prompt.casefold().strip(), selected, table)
        if key in self.prompts:
            raise ValueError(f"Duplicate prompt and context in {split} and {self.prompts[key]}: {prompt}")
        self.prompts[key] = split
        available = available_actions(self.contract, prompt, selected, table)
        if action not in available or target not in TARGETS:
            raise ValueError(f"Action or target unavailable for {prompt!r}: {action}, {target}")
        if action in {"insert_text", "replace_text", "remove_literal"} and (not text or text not in prompt):
            raise ValueError(f"Literal argument must occur verbatim: {prompt!r}")
        system = self.contract[0].replace("%1", "Text is selected." if selected else "No text is selected.")
        decision = {"action": action, "target": target, "text": str(text)}
        self.rows[split].append({
            "prompt": [{"role": "system", "content": system}, {"role": "user", "content": prompt}],
            "completion": [{"role": "assistant", "content": json.dumps(decision, ensure_ascii=False, separators=(",", ":"))}],
            "chat_template_kwargs": {"enable_thinking": False},
            "available_actions": available,
            "family": family,
        })

    def variants(self, family, split, commands, action, target="", text="", **context):
        for command in commands:
            self.add(split, family, command, action, target, text, **context)


def add_deletions(data):
    counts = ("two", "three", "four", "five", "six", "seven", "eight", "nine", "ten")
    for number in range(2, 31):
        word = counts[number - 2] if number <= 10 else str(number)
        data.variants("first_paragraphs", "train", (
            f"Delete the first {number} paragraphs.",
            f"Please remove the first {word} paragraphs from this document.",
            f"Could you erase the first {number} paragraphs in the document body?",
            f"I need you to drop the first {word} paragraphs.",
        ), "delete_first_paragraphs", "document", str(number))
        data.variants("numbered_paragraph", "train", (
            f"Delete paragraph {number}.",
            f"Please remove paragraph number {number} from the body.",
            f"Can you erase paragraph #{number} in this document?",
            f"I need you to drop paragraph {number} from the document.",
        ), "delete_numbered_paragraph", "document", str(number))
    ordinals = ("second", "third", "fourth", "fifth", "sixth", "seventh", "eighth", "ninth", "tenth")
    for number, ordinal in enumerate(ordinals, 2):
        data.add("train", "numbered_paragraph", f"Erase the {ordinal} paragraph in the main text.",
                 "delete_numbered_paragraph", "document", str(number))
    for split, numbers in (("validation", range(31, 41)), ("test", range(41, 51))):
        for number in numbers:
            data.add(split, "first_paragraphs", f"In the body of this file, get rid of the first {number} paragraphs.",
                     "delete_first_paragraphs", "document", str(number))
            data.add(split, "numbered_paragraph", f"I want paragraph {number} erased; please delete that paragraph alone.",
                     "delete_numbered_paragraph", "document", str(number))

    target_commands = (
        ("first_line", "first line"),
        ("first_paragraph", "first paragraph"),
        ("last_paragraph", "last paragraph"),
        ("selected_paragraphs", "selected paragraphs"),
    )
    for target, label in target_commands:
        selected = target == "selected_paragraphs"
        for verb in ("Delete", "Remove", "Erase", "Drop", "Get rid of", "Take out"):
            data.variants("delete_range", "train", (f"{verb} the {label}.", f"Please {verb.lower()} the {label} in my document."),
                          "delete_text", target, selected=selected)
        data.add("validation", "delete_range", f"I no longer need the {label}; delete it in this file.", "delete_text", target, selected=selected)
        data.add("test", "delete_range", f"From my current draft, erase the {label} completely.", "delete_text", target, selected=selected)

    for split, literals in (
        ("train", ("*", "#", "@", "TODO", "DRAFT", "•", "—", "!", "%", "&", "§", "™", "✓", "é", "[note]", "TEMP")),
        ("validation", ("~", "+", "REVIEW", "©")),
        ("test", ("=", "_", "PLACEHOLDER", "°")),
    ):
        for literal in literals:
            for target, phrase in (("first_line", "the first line"), ("first_paragraph", "the first paragraph"),
                                   ("last_paragraph", "the last paragraph"), ("selection", "the selection"),
                                   ("document", "the entire document")):
                selected = target == "selection"
                templates = {
                    "train": ('Remove all "{x}" characters from {where}.', 'Delete every occurrence of "{x}" in {where}.',
                              'Please strip "{x}" from {where}, leaving the surrounding text.'),
                    "validation": ('In {where}, erase each occurrence of "{x}".',),
                    "test": ('From {where}, wipe out the literal "{x}" wherever it occurs.',),
                }
                data.variants("literal_removal", split, (p.format(x=literal, where=phrase) for p in templates[split]),
                              "remove_literal", target, literal, selected=selected)


def add_formatting(data):
    operations = (
        ("uppercase", "convert {where} to upper case", "capitalize every letter in {where}"),
        ("lowercase", "convert {where} to lowercase", "make every letter lowercase in {where}"),
        ("bold", "make {where} bold", "apply bold weight to {where}"),
        ("unbold", "remove bold from {where}", "use regular weight for {where}"),
        ("italic", "italicize {where}", "put {where} in italics"),
        ("unitalic", "remove italics from {where}", "turn off italics in {where}"),
        ("underline", "underline {where}", "add underlining to {where}"),
        ("no_underline", "remove underlining from {where}", "turn off the underline in {where}"),
        ("strikethrough", "apply strikethrough to {where}", "strike through {where}"),
        ("left", "align {where} to the left", "left-align {where}"),
        ("center", "center {where}", "apply centered alignment to {where}"),
        ("right", "align {where} to the right", "right-align {where}"),
        ("justify", "justify {where}", "align {where} to both margins"),
        ("indent", "increase the indent of {where}", "move the indent in for {where}"),
        ("outdent", "decrease the indent of {where}", "outdent {where}"),
        ("bullets", "apply bullet points to {where}", "make {where} a bulleted list"),
        ("numbering", "apply a numbered list to {where}", "number {where} as a list"),
    )
    targets = (("first_paragraph", "the first paragraph"), ("last_paragraph", "the last paragraph"),
               ("selection", "the selected text"), ("document", "the entire document"))
    for action, primary, alternate in operations:
        for target, where in targets:
            selected = target == "selection"
            commands = [p.format(where=where) for p in (primary, alternate)]
            data.variants("format", "train", (
                commands[0].capitalize() + ".",
                f"Please {commands[0]}.",
                f"Could you {commands[1]}?",
                f"I want you to {commands[1]}.",
            ), action, target, selected=selected)
            data.add("validation", "format", f"For this edit, {commands[1]}.", action, target, selected=selected)
            data.add("test", "format", f"In my current draft, {commands[0]}.", action, target, selected=selected)

    properties = (
        ("font", "font family", ("Liberation Serif", "Arial", "Noto Sans", "Calibri", "Georgia", "Cambria")),
        ("font_size", "font size in points", ("10", "11", "12", "14", "16", "18", "20", "24")),
        ("color", "text color", ("red", "blue", "green", "purple", "navy", "#663399", "#d14334", "orange")),
        ("highlight", "highlight color", ("yellow", "cyan", "pink", "lightgreen", "#ffddee", "silver")),
        ("paragraph_style", "paragraph style", ("Heading 1", "Heading 2", "Heading 3", "Title", "Subtitle", "Normal")),
        ("line_spacing", "line spacing multiplier", ("1", "1.15", "1.2", "1.5", "1.75", "2")),
    )
    for action, label, values in properties:
        for target, where in targets[:3]:
            selected = target == "selection"
            for value in values[:-2]:
                data.variants("format_value", "train", (
                    f"Set the {label} of {where} to {value}.",
                    f"Please use {value} for the {label} of {where}.",
                    f"Change {where} to use {value} as its {label}.",
                ), action, target, value, selected=selected)
            data.add("validation", "format_value", f"For {where}, make its {label} {values[-2]}.",
                     action, target, values[-2], selected=selected)
            data.add("test", "format_value", f"Apply {values[-1]} as the {label} on {where}, please.",
                     action, target, values[-1], selected=selected)


def add_text_and_tables(data):
    for split, values in (
        ("train", ("Project Notes", "Meeting at 4 PM", "This is Calligra", "Check the totals", "Appendix B",
                   "Status updated", "Budget: 42", "Hello, world!", "Version 1.2", "Next steps", "Draft ready", "Café")),
        ("validation", ("Updated inventory", "Reference 309", "Résumé")),
        ("test", ("Launch overview", "Appendix 19", "Team Delta", "Final review")),
    ):
        for value in values:
            for target, where in (("cursor", "at the cursor"), ("before_picture", "before the picture"), ("after_picture", "after the picture")):
                commands = {
                    "train": (f'Insert the text "{value}" {where}.', f'Please type "{value}" {where}.',
                              f'Put "{value}" {where} in the document.'),
                    "validation": (f'In the current document, write the exact words "{value}" {where}.',),
                    "test": (f'Add "{value}" {where}, using that exact wording.',),
                }
                data.variants("insert_text", split, commands[split], "insert_text", target, value)
            data.add(split, "replace_text", f'Replace the selected text with "{value}".', "replace_text", "selection", value, selected=True)
            data.add(split, "find", f'Find "{value}" in this document.', "find", "", value)
            data.add(split, "heading", f'Go to the heading "{value}".', "go_to_heading", "", value)

    for split, dimensions in (
        ("train", [(r, c) for r in range(2, 8) for c in range(2, 6)]),
        ("validation", [(8, c) for c in range(2, 6)]),
        ("test", [(9, c) for c in range(2, 6)]),
    ):
        for rows, columns in dimensions:
            commands = {
                "train": (f"Insert a table with {rows} rows and {columns} columns.",
                          f"Please insert a {rows}x{columns} table at the cursor."),
                "validation": (f"Make a new table of {rows} rows and {columns} columns right here.",),
                "test": (f"At the cursor, add a table with {rows} rows and {columns} columns.",),
            }
            data.variants("table_create", split, commands[split], "insert_table", "", f"{rows}x{columns}", table=False)

    for action, phrase in (
        ("row_above", "insert a row above this row"), ("row_below", "insert a row below this row"),
        ("column_left", "insert a table column to the left"), ("column_right", "insert a table column to the right"),
        ("delete_row", "delete the current table row"), ("delete_column", "delete the current table column"),
        ("merge_cells", "merge the selected table cells"), ("split_cells", "split the selected table cells"),
    ):
        context = {"selected": action in {"merge_cells", "split_cells"}, "table": True}
        data.variants("table_edit", "train", (
            phrase.capitalize() + ".", f"Please {phrase}.", f"Can you {phrase} in this table?",
            f"I want to {phrase} now.",
        ), action, **context)
        data.add("validation", "table_edit", f"In the open table, {phrase}.", action, **context)
        data.add("test", "table_edit", f"On this table, my next edit is to {phrase}.", action, **context)


def add_controls(data):
    for action, phrase in (
        ("insert_image", "insert a new image here"), ("undo", "undo the last edit"), ("redo", "redo the last edit"),
        ("save", "save the current document"), ("save_as", "open Save As for this file"), ("export_pdf", "export the document as a PDF"),
        ("find_replace", "open find and replace"), ("start_document", "go to the start of the document"),
        ("end_document", "go to the end of the document"), ("select_all", "select all text in the document"),
        ("page_break", "insert a page break at the cursor"), ("line_break", "insert a soft line break"),
        ("create_header", "add a page header"), ("create_footer", "add a page footer"),
        ("paragraph_dialog", "open paragraph formatting settings"), ("font_dialog", "open the font formatting dialog"),
    ):
        data.variants("editor_command", "train", (
            phrase.capitalize() + ".", f"Please {phrase}.", f"Could you {phrase}?",
            f"I would like you to {phrase}.", f"Now {phrase}.", f"Can you {phrase} for me?",
        ), action)
        data.add("validation", "editor_command", f"In Calligra Words, {phrase}.", action)
        data.add("test", "editor_command", f"For my open file, {phrase}.", action)

    for split, pages in (("train", range(2, 20)), ("validation", range(20, 27)), ("test", range(27, 34))):
        for page in pages:
            data.add(split, "navigation", f"Take me to page {page} of the document.", "go_to_page", "", str(page))
            if split == "train":
                data.add(split, "navigation", f"Please go to page {page}.", "go_to_page", "", str(page))

    for split, domains in (
        ("train", ("office automation", "renewable energy", "Karachi", "the school project", "water conservation", "local holidays",
                   "library hours", "team planning", "road safety", "gardening", "public transport", "travel plans")),
        ("validation", ("a weekly plan", "ocean life", "winter travel", "the science fair")),
        ("test", ("Pakistan", "volunteer work", "workplace accessibility", "city parks", "a book fair")),
    ):
        for domain in domains:
            for form in ("essay", "article", "summary", "report", "outline", "speech"):
                data.add(split, "draft", f"Generate a {form} about {domain}.", "answer_question")
            data.add(split, "draft", f"Write a short introduction about {domain} for me.", "answer_question")

    for action, phrase in (
        ("answer_question", "How can I delete the last paragraph?"),
        ("answer_question", "How do I add an image to a page?"),
        ("answer_question", "Explain how I can make selected text uppercase."),
        ("answer_question", "What would happen if I delete the first two paragraphs?"),
        ("clarify", "Delete the second or third paragraph."),
        ("clarify", "Change it."),
        ("clarify", "Delete the first paragraph and insert a picture."),
        ("clarify", "Apply a drop cap to this paragraph."),
        ("clarify", "Remove everything that looks unnecessary."),
        ("clarify", "Convert every drawing into an editable spreadsheet."),
        ("clarify", "Delete the highlighted paragraph."),
        ("clarify", "Rewrite my selection in a formal tone."),
    ):
        data.variants("no_edit", "train", (phrase, f"Please help with this: {phrase}", f"For this document: {phrase}"), action)
        data.add("validation", "no_edit", f"My request is: {phrase}", action)
        data.add("test", "no_edit", f"I have a question or request: {phrase}", action)

    for target, where in (("selection", "the selected text"), ("first_paragraph", "the first paragraph"),
                          ("last_paragraph", "the last paragraph")):
        action = "rephrase_selection" if target == "selection" else "rephrase_text"
        for style in ("more formal", "easier to read", "more concise", "clearer", "more professional", "more approachable"):
            data.add("train", "rewrite", f"Rewrite {where} to sound {style}.", action, target, selected=target == "selection")
        data.add("validation", "rewrite", f"Please polish the wording of {where}.", action, target, selected=target == "selection")
        data.add("test", "rewrite", f"Rephrase {where} so the meaning stays the same and the writing flows better.",
                 action, target, selected=target == "selection")


def add_smoke_cases(data):
    cases = [
        ("delete first two paragraphs", "delete_first_paragraphs", "document", "2", False),
        ("Could you take out the third paragraph?", "delete_numbered_paragraph", "document", "3", False),
        ('remove all "*" characters from 1st line.', "remove_literal", "first_line", "*", False),
        ("Make the first paragraph uppercase without changing the others", "uppercase", "first_paragraph", "", False),
        ("Make the last paragraph bold", "bold", "last_paragraph", "", False),
        ('insert text "this is calligra" after the picture', "insert_text", "after_picture", "this is calligra", False),
        ("generate an essay on pakistan", "answer_question", "", "", False),
        ("How do I delete paragraph number four?", "answer_question", "", "", False),
        ("Could you remove either paragraph 2 or paragraph 3?", "clarify", "", "", False),
        ("Please remove the selected paragraphs only", "delete_text", "selected_paragraphs", "", True),
        ("Give the highlighted passage a more formal tone", "rephrase_selection", "selection", "", True),
        ("Add a 4 by 7 table", "insert_table", "", "4x7", False),
    ]
    for prompt, action, target, text, selected in cases:
        data.add("smoke", "reported_or_regression", prompt, action, target, text, selected=selected)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, default=ROOT / "build-win" / "words-ai-training" / "dataset")
    args = parser.parse_args()
    data = Dataset(production_contract())
    add_deletions(data)
    add_formatting(data)
    add_text_and_tables(data)
    add_controls(data)
    add_smoke_cases(data)
    args.out.mkdir(parents=True, exist_ok=True)
    counts = {}
    rng = random.Random(20261222)
    for split, rows in data.rows.items():
        if split != "smoke":
            rng.shuffle(rows)
        counts[split] = {
            "examples": len(rows),
            "families": dict(sorted(Counter(row["family"] for row in rows).items())),
            "actions": len({json.loads(row["completion"][0]["content"])["action"] for row in rows}),
        }
        with (args.out / f"{split}.jsonl").open("w", encoding="utf-8", newline="\n") as handle:
            for row in rows:
                handle.write(json.dumps(row, ensure_ascii=False) + "\n")
    (args.out / "manifest.json").write_text(json.dumps({"synthetic": True, "splits": counts}, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(counts, indent=2))


if __name__ == "__main__":
    main()
