#!/usr/bin/env python3
"""
Prompt Log Editor
-----------------
A standard-library tkinter application for creating and revising prompt logs
in the supplied JSON format.

Features:
- Edit session metadata and the final session summary.
- Browse all 11 project phases.
- Add as many entries/iterations as needed within each phase.
- Edit and delete entries.
- Load and save JSON files.
- Preserve additional fields found in a loaded JSON file.
- Import os as requested.

Run with: python promptlog_editor.py
"""

import os
import json
import copy
import tkinter as tk
from tkinter import ttk, filedialog, messagebox


SESSION_TEMPLATE = {
    "title": "",
    "student_name": "",
    "date_started": "",
    "learning_context": "",
    "overall_learning_goal": "",
    "final_deliverable_or_outcome": "",
}

SUMMARY_TEMPLATE = {
    "most_important_learning": [],
    "major_changes_in_my_understanding": [],
    "final_conclusion_or_solution": "",
    "skills_or_strategies_practiced": [],
    "follow_up_questions": [],
}

# Each phase specifies its fixed title, purpose, and entry-field types.
# "text" fields are edited as multiline text; "list" fields use one item per line.
PHASE_TEMPLATES = [
    ("1. Problem encounter and initial understanding",
     "Understand the situation and record initial reactions.",
     [
         ("turn_or_date", "text"),
         ("problem_or_situation_presented", "text"),
         ("initial_prompt_to_chatbot", "text"),
         ("initial_understanding", "text"),
         ("initial_assumptions", "list"),
         ("questions_or_concerns", "list"),
         ("chatbot_contribution", "text"),
         ("what_i_learned", "text"),
         ("next_prompt_or_action", "text"),
     ]),
    ("2. Problem formulation",
     "Define the problem, its scope, and what a successful outcome would look like.",
     [
         ("turn_or_date", "text"), ("prompt_to_chatbot", "text"),
         ("problem_statement", "text"), ("who_or_what_is_affected", "text"),
         ("context_and_scope", "text"), ("known_information", "list"),
         ("unknown_information", "list"), ("assumptions_to_check", "list"),
         ("constraints", "list"), ("success_criteria", "list"),
         ("how_my_problem_framing_changed", "text"), ("next_prompt_or_action", "text"),
     ]),
    ("3. Generate ideas and explore the solution space",
     "Identify and compare possible explanations or approaches before choosing one.",
     [
         ("turn_or_date", "text"), ("prompt_to_chatbot", "text"),
         ("ideas_or_approaches_suggested", "list"), ("new_concepts_or_methods_learned", "list"),
         ("comparison_criteria", "list"), ("advantages_and_limitations", "list"),
         ("ideas_ruled_out_and_why", "list"), ("promising_directions", "list"),
         ("assumptions_or_beliefs_revised", "list"), ("remaining_questions", "list"),
         ("next_prompt_or_action", "text"),
     ]),
    ("4. Identify learning needs and plan inquiry",
     "Decide what must be learned or investigated to address the problem.",
     [
         ("turn_or_date", "text"), ("prompt_to_chatbot", "text"),
         ("what_i_already_know", "list"), ("what_i_need_to_learn", "list"),
         ("questions_to_investigate", "list"), ("possible_sources_or_methods", "list"),
         ("how_i_will_judge_source_reliability", "text"), ("inquiry_plan", "list"),
         ("chatbot_claims_to_verify", "list"), ("next_prompt_or_action", "text"),
     ]),
    ("5. Self-directed learning and research",
     "Gather information, develop understanding, and check important claims.",
     [
         ("turn_or_date", "text"), ("learning_question", "text"),
         ("prompt_to_chatbot", "text"), ("key_explanation_or_information", "text"),
         ("important_terms_or_concepts", "list"), ("sources_consulted", "list"),
         ("evidence_found", "list"), ("what_i_understand_now", "text"),
         ("what_remains_uncertain", "list"), ("claims_verified_or_corrected", "list"),
         ("how_this_changes_my_approach", "text"), ("next_prompt_or_action", "text"),
     ]),
    ("6. Synthesize learning and select an approach",
     "Combine what has been learned and make a reasoned choice about how to proceed.",
     [
         ("turn_or_date", "text"), ("prompt_to_chatbot", "text"),
         ("main_findings", "list"), ("how_findings_connect_to_the_problem", "text"),
         ("approaches_considered", "list"), ("chosen_approach", "text"),
         ("reason_for_choice", "text"), ("evidence_supporting_choice", "list"),
         ("tradeoffs_and_risks", "list"), ("alternatives_not_chosen_and_why", "list"),
         ("next_prompt_or_action", "text"),
     ]),
    ("7. Solution design",
     "Specify the proposed solution, its requirements, and how it should work.",
     [
         ("turn_or_date", "text"), ("design_prompt_to_chatbot", "text"),
         ("solution_goal", "text"), ("requirements", "list"),
         ("design_or_solution_description", "text"), ("key_design_decisions", "list"),
         ("resources_or_dependencies", "list"), ("expected_outcomes", "list"),
         ("risks_and_mitigations", "list"), ("questions_to_resolve", "list"),
         ("how_the_design_addresses_success_criteria", "text"), ("next_prompt_or_action", "text"),
     ]),
    ("8. Implementation",
     "Carry out the solution plan and record decisions, adaptations, and obstacles.",
     [
         ("turn_or_date", "text"), ("implementation_prompt_to_chatbot", "text"),
         ("implementation_goal", "text"), ("planned_steps", "list"),
         ("steps_completed", "list"), ("chatbot_contribution_used", "text"),
         ("what_i_adapted_or_rejected", "list"), ("obstacles_or_unexpected_results", "list"),
         ("changes_to_the_plan_and_why", "list"), ("current_status", "text"),
         ("next_prompt_or_action", "text"),
     ]),
    ("9. Test and evaluate",
     "Check the solution against evidence and the original success criteria.",
     [
         ("turn_or_date", "text"), ("testing_prompt_to_chatbot", "text"),
         ("success_criteria_checked", "list"), ("test_or_evaluation_method", "text"),
         ("expected_results", "text"), ("observed_results", "text"),
         ("evidence_collected", "list"), ("what_worked", "list"),
         ("what_did_not_work", "list"), ("possible_explanations", "list"),
         ("chatbot_suggestions", "list"), ("revision_or_retesting_decision", "text"),
         ("next_prompt_or_action", "text"),
     ]),
    ("10. Present or communicate the solution",
     "Explain the problem, reasoning, solution, and evidence to an audience.",
     [
         ("turn_or_date", "text"), ("prompt_to_chatbot", "text"),
         ("intended_audience", "text"), ("key_message", "text"),
         ("problem_and_context_summary", "text"), ("solution_summary", "text"),
         ("evidence_and_reasoning_to_present", "list"), ("limitations_to_disclose", "list"),
         ("format_or_presentation_plan", "text"), ("feedback_received", "list"),
         ("changes_made_after_feedback", "list"), ("next_prompt_or_action", "text"),
     ]),
    ("11. Final reflection and transfer",
     "Reflect on the outcome and learning process, and consider how learning transfers to future problems.",
     [
         ("turn_or_date", "text"), ("final_outcome", "text"),
         ("was_the_problem_addressed", "text"), ("evidence_for_my_conclusion", "list"),
         ("what_i_learned", "list"), ("how_my_understanding_changed", "text"),
         ("how_my_prompts_evolved", "text"), ("most_useful_chatbot_contributions", "list"),
         ("chatbot_claims_i_had_to_check_or_correct", "list"),
         ("what_i_would_do_differently", "list"),
         ("remaining_uncertainties_or_limitations", "list"),
         ("where_i_can_apply_this_learning", "list"),
         ("question_or_goal_for_future_learning", "text"),
     ]),
]


def make_empty_entry(field_specs):
    """Create a blank entry matching a phase's schema."""
    return {key: ([] if kind == "list" else "") for key, kind in field_specs}


def make_new_document():
    """Create a new prompt log with the full supplied phase structure."""
    phases = []
    for name, purpose, field_specs in PHASE_TEMPLATES:
        phases.append({
            "phase": name,
            "purpose": purpose,
            "entries": [make_empty_entry(field_specs)],
        })
    return {
        "promptlog": {
            "session": copy.deepcopy(SESSION_TEMPLATE),
            "phases": phases,
            "session_summary": copy.deepcopy(SUMMARY_TEMPLATE),
        }
    }


def humanize(key):
    """Convert a JSON key into a readable form label."""
    return key.replace("_", " ").strip().capitalize()


class ScrollableFrame(ttk.Frame):
    """A frame whose contents can be scrolled vertically."""
    def __init__(self, master, **kwargs):
        super().__init__(master, **kwargs)
        self.canvas = tk.Canvas(self, highlightthickness=0)
        self.scrollbar = ttk.Scrollbar(self, orient="vertical", command=self.canvas.yview)
        self.inner = ttk.Frame(self.canvas, padding=(8, 8, 16, 8))
        self.window_id = self.canvas.create_window((0, 0), window=self.inner, anchor="nw")
        self.canvas.configure(yscrollcommand=self.scrollbar.set)
        self.canvas.pack(side="left", fill="both", expand=True)
        self.scrollbar.pack(side="right", fill="y")
        self.inner.bind("<Configure>", self._on_inner_configure)
        self.canvas.bind("<Configure>", self._on_canvas_configure)
        self.canvas.bind_all("<MouseWheel>", self._on_mousewheel)

    def _on_inner_configure(self, _event=None):
        self.canvas.configure(scrollregion=self.canvas.bbox("all"))

    def _on_canvas_configure(self, event):
        self.canvas.itemconfigure(self.window_id, width=event.width)

    def _on_mousewheel(self, event):
        try:
            self.canvas.yview_scroll(int(-1 * (event.delta / 120)), "units")
        except tk.TclError:
            pass


class PromptLogEditor(tk.Tk):
    def __init__(self):
        super().__init__()
        self.title("Prompt Log Editor")
        self.geometry("1120x780")
        self.minsize(820, 580)

        self.document = make_new_document()
        self.current_path = None
        self.current_phase_index = 0
        self.current_entry_index = 0
        self.field_widgets = {}
        self.session_widgets = {}
        self.summary_widgets = {}
        self._loading = False

        self._build_menu()
        self._build_layout()
        self._show_session()
        self._refresh_phase_list()
        self._select_phase(0)

    @property
    def root_data(self):
        return self.document.setdefault("promptlog", {})

    def _build_menu(self):
        menu = tk.Menu(self)
        file_menu = tk.Menu(menu, tearoff=False)
        file_menu.add_command(label="New", command=self.new_document, accelerator="Ctrl+N")
        file_menu.add_command(label="Open…", command=self.open_document, accelerator="Ctrl+O")
        file_menu.add_command(label="Save", command=self.save_document, accelerator="Ctrl+S")
        file_menu.add_command(label="Save As…", command=self.save_as)
        file_menu.add_separator()
        file_menu.add_command(label="Exit", command=self.destroy)
        menu.add_cascade(label="File", menu=file_menu)
        self.config(menu=menu)
        self.bind("<Control-n>", lambda _e: self.new_document())
        self.bind("<Control-o>", lambda _e: self.open_document())
        self.bind("<Control-s>", lambda _e: self.save_document())

    def _build_layout(self):
        toolbar = ttk.Frame(self, padding=8)
        toolbar.pack(fill="x")
        ttk.Button(toolbar, text="New log", command=self.new_document).pack(side="left", padx=(0, 6))
        ttk.Button(toolbar, text="Open JSON…", command=self.open_document).pack(side="left", padx=6)
        ttk.Button(toolbar, text="Save", command=self.save_document).pack(side="left", padx=6)
        ttk.Button(toolbar, text="Save As…", command=self.save_as).pack(side="left", padx=6)
        self.path_label = ttk.Label(toolbar, text="New prompt log", anchor="e")
        self.path_label.pack(side="right", fill="x", expand=True, padx=8)

        self.notebook = ttk.Notebook(self)
        self.notebook.pack(fill="both", expand=True, padx=8, pady=(0, 8))

        self.session_tab = ttk.Frame(self.notebook)
        self.phases_tab = ttk.Frame(self.notebook)
        self.summary_tab = ttk.Frame(self.notebook)
        self.notebook.add(self.session_tab, text="Session")
        self.notebook.add(self.phases_tab, text="Project phases")
        self.notebook.add(self.summary_tab, text="Session summary")

        self.session_scroll = ScrollableFrame(self.session_tab)
        self.session_scroll.pack(fill="both", expand=True)
        self.summary_scroll = ScrollableFrame(self.summary_tab)
        self.summary_scroll.pack(fill="both", expand=True)

        left = ttk.Frame(self.phases_tab, padding=8)
        left.pack(side="left", fill="y")
        right = ttk.Frame(self.phases_tab)
        right.pack(side="left", fill="both", expand=True)

        ttk.Label(left, text="Project phases", font=("", 10, "bold")).pack(anchor="w", pady=(0, 6))
        self.phase_listbox = tk.Listbox(left, width=38, height=16, exportselection=False)
        self.phase_listbox.pack(fill="y", expand=True)
        self.phase_listbox.bind("<<ListboxSelect>>", self._on_phase_selected)

        ttk.Label(left, text="Entries / iterations", font=("", 10, "bold")).pack(anchor="w", pady=(14, 6))
        self.entry_listbox = tk.Listbox(left, width=38, height=8, exportselection=False)
        self.entry_listbox.pack(fill="y", expand=True)
        self.entry_listbox.bind("<<ListboxSelect>>", self._on_entry_selected)

        entry_buttons = ttk.Frame(left)
        entry_buttons.pack(fill="x", pady=(6, 0))
        ttk.Button(entry_buttons, text="Add iteration", command=self.add_entry).pack(fill="x", pady=2)
        ttk.Button(entry_buttons, text="Delete iteration", command=self.delete_entry).pack(fill="x", pady=2)

        self.phase_heading = ttk.Label(right, text="", font=("", 12, "bold"), wraplength=760)
        self.phase_heading.pack(anchor="w", padx=10, pady=(10, 2))
        self.phase_purpose = ttk.Label(right, text="", wraplength=760, foreground="#555555")
        self.phase_purpose.pack(anchor="w", padx=10, pady=(0, 8))
        self.entry_heading = ttk.Label(right, text="", font=("", 10, "bold"))
        self.entry_heading.pack(anchor="w", padx=10, pady=(0, 4))
        self.entry_scroll = ScrollableFrame(right)
        self.entry_scroll.pack(fill="both", expand=True)

        bottom = ttk.Frame(self, padding=(8, 0, 8, 8))
        bottom.pack(fill="x")
        ttk.Label(
            bottom,
            text="Tip: list fields use one item per line. Save regularly to preserve your prompt logs.",
            foreground="#555555"
        ).pack(side="left")

    def _add_form_fields(self, parent, data, widgets_store, field_types=None):
        for child in parent.winfo_children():
            child.destroy()
        widgets_store.clear()
        row = 0
        for key, value in data.items():
            # The fixed phase and purpose are metadata, not entry fields.
            if key in ("phase", "purpose", "entries"):
                continue
            kind = (field_types or {}).get(key)
            if kind is None:
                kind = "list" if isinstance(value, list) else "text"
            ttk.Label(parent, text=humanize(key), font=("", 9, "bold")).grid(
                row=row, column=0, sticky="nw", padx=(0, 12), pady=(6, 2)
            )
            if kind == "list":
                widget = tk.Text(parent, height=3, wrap="word", undo=True)
                widget.insert("1.0", "\n".join(str(item) for item in (value or [])))
            else:
                # Text widgets comfortably support both short and long content.
                widget = tk.Text(parent, height=3 if len(str(value or "")) < 180 else 6,
                                 wrap="word", undo=True)
                widget.insert("1.0", str(value or ""))
            widget.grid(row=row, column=1, sticky="ew", pady=(4, 4))
            parent.grid_columnconfigure(1, weight=1)
            widgets_store[key] = (widget, kind)
            row += 1

    def _read_widgets(self, widgets_store):
        result = {}
        for key, (widget, kind) in widgets_store.items():
            value = widget.get("1.0", "end-1c")
            if kind == "list":
                result[key] = [line.strip() for line in value.splitlines() if line.strip()]
            else:
                result[key] = value.strip()
        return result

    def _show_session(self):
        session = self.root_data.setdefault("session", copy.deepcopy(SESSION_TEMPLATE))
        # Retain unknown keys in a loaded file and show them too.
        self._add_form_fields(self.session_scroll.inner, session, self.session_widgets)

    def _show_summary(self):
        summary = self.root_data.setdefault("session_summary", copy.deepcopy(SUMMARY_TEMPLATE))
        self._add_form_fields(self.summary_scroll.inner, summary, self.summary_widgets)

    def _commit_session(self):
        if self.session_widgets:
            self.root_data["session"].update(self._read_widgets(self.session_widgets))

    def _commit_summary(self):
        if self.summary_widgets:
            self.root_data["session_summary"].update(self._read_widgets(self.summary_widgets))

    def _commit_current_entry(self):
        if not self.field_widgets:
            return
        phases = self.root_data.get("phases", [])
        if 0 <= self.current_phase_index < len(phases):
            entries = phases[self.current_phase_index].setdefault("entries", [])
            if 0 <= self.current_entry_index < len(entries):
                entries[self.current_entry_index].update(self._read_widgets(self.field_widgets))

    def _commit_all(self):
        self._commit_session()
        self._commit_summary()
        self._commit_current_entry()

    def _refresh_phase_list(self):
        self.phase_listbox.delete(0, "end")
        for phase in self.root_data.get("phases", []):
            self.phase_listbox.insert("end", phase.get("phase", "Untitled phase"))

    def _select_phase(self, index):
        phases = self.root_data.get("phases", [])
        if not phases:
            return
        index = max(0, min(index, len(phases) - 1))
        self.current_phase_index = index
        self.phase_listbox.selection_clear(0, "end")
        self.phase_listbox.selection_set(index)
        self.phase_listbox.activate(index)
        phase = phases[index]
        self.phase_heading.configure(text=phase.get("phase", "Untitled phase"))
        self.phase_purpose.configure(text=phase.get("purpose", ""))
        self._refresh_entry_list()
        self._show_entry(0)

    def _on_phase_selected(self, _event=None):
        selected = self.phase_listbox.curselection()
        if not selected:
            return
        self._commit_current_entry()
        self._select_phase(selected[0])

    def _refresh_entry_list(self):
        self.entry_listbox.delete(0, "end")
        phases = self.root_data.get("phases", [])
        if not (0 <= self.current_phase_index < len(phases)):
            return
        entries = phases[self.current_phase_index].setdefault("entries", [])
        for i, entry in enumerate(entries):
            turn = str(entry.get("turn_or_date", "")).strip()
            label = f"Iteration {i + 1}"
            if turn:
                label += f" — {turn}"
            self.entry_listbox.insert("end", label)

    def _on_entry_selected(self, _event=None):
        selected = self.entry_listbox.curselection()
        if not selected:
            return
        self._commit_current_entry()
        self._show_entry(selected[0])

    def _show_entry(self, index):
        phases = self.root_data.get("phases", [])
        if not (0 <= self.current_phase_index < len(phases)):
            return
        entries = phases[self.current_phase_index].setdefault("entries", [])
        if not entries:
            entries.append(self._blank_entry_for_phase(self.current_phase_index))
        index = max(0, min(index, len(entries) - 1))
        self.current_entry_index = index
        self.entry_listbox.selection_clear(0, "end")
        self.entry_listbox.selection_set(index)
        self.entry_listbox.activate(index)
        self.entry_heading.configure(text=f"Iteration {index + 1} of {len(entries)}")
        phase_spec = self._phase_spec(self.current_phase_index)
        field_types = dict(phase_spec[2]) if phase_spec else None
        self._add_form_fields(
            self.entry_scroll.inner, entries[index], self.field_widgets, field_types
        )

    def _phase_spec(self, index):
        phases = self.root_data.get("phases", [])
        if 0 <= index < len(phases):
            name = phases[index].get("phase")
            for spec in PHASE_TEMPLATES:
                if spec[0] == name:
                    return spec
        return PHASE_TEMPLATES[index] if index < len(PHASE_TEMPLATES) else None

    def _blank_entry_for_phase(self, index):
        spec = self._phase_spec(index)
        if spec:
            return make_empty_entry(spec[2])
        return {"turn_or_date": ""}

    def add_entry(self):
        self._commit_current_entry()
        phases = self.root_data.get("phases", [])
        if not (0 <= self.current_phase_index < len(phases)):
            return
        phase = phases[self.current_phase_index]
        entries = phase.setdefault("entries", [])
        entries.append(self._blank_entry_for_phase(self.current_phase_index))
        self._refresh_entry_list()
        self._show_entry(len(entries) - 1)

    def delete_entry(self):
        self._commit_current_entry()
        phases = self.root_data.get("phases", [])
        if not (0 <= self.current_phase_index < len(phases)):
            return
        entries = phases[self.current_phase_index].setdefault("entries", [])
        if not entries:
            return
        if not messagebox.askyesno("Delete iteration", "Delete the selected iteration? This cannot be undone."):
            return
        del entries[self.current_entry_index]
        if not entries:
            entries.append(self._blank_entry_for_phase(self.current_phase_index))
        self._refresh_entry_list()
        self._show_entry(min(self.current_entry_index, len(entries) - 1))

    def new_document(self):
        self._commit_all()
        if not messagebox.askyesno("New prompt log", "Create a new prompt log? Save current changes first if needed."):
            return
        self.document = make_new_document()
        self.current_path = None
        self.path_label.configure(text="New prompt log")
        self.session_widgets.clear()
        self.summary_widgets.clear()
        self.field_widgets.clear()
        self._show_session()
        self._show_summary()
        self._refresh_phase_list()
        self._select_phase(0)

    def open_document(self):
        path = filedialog.askopenfilename(
            title="Open prompt log JSON",
            filetypes=[("JSON files", "*.json"), ("All files", "*.*")]
        )
        if not path:
            return
        try:
            with open(path, "r", encoding="utf-8") as handle:
                loaded = json.load(handle)
            if not isinstance(loaded, dict) or "promptlog" not in loaded:
                raise ValueError('The file must contain a top-level "promptlog" object.')
            promptlog = loaded["promptlog"]
            if not isinstance(promptlog, dict):
                raise ValueError('"promptlog" must be a JSON object.')
            promptlog.setdefault("session", copy.deepcopy(SESSION_TEMPLATE))
            promptlog.setdefault("phases", [])
            promptlog.setdefault("session_summary", copy.deepcopy(SUMMARY_TEMPLATE))
            if not isinstance(promptlog["phases"], list):
                raise ValueError('"phases" must be a JSON array.')
            for phase in promptlog["phases"]:
                if not isinstance(phase, dict):
                    raise ValueError("Each phase must be a JSON object.")
                phase.setdefault("entries", [])
                if not isinstance(phase["entries"], list):
                    raise ValueError('Each phase "entries" field must be a JSON array.')
                if not phase["entries"]:
                    idx = next((i for i, spec in enumerate(PHASE_TEMPLATES)
                                if spec[0] == phase.get("phase")), 0)
                    phase["entries"].append(self._blank_entry_for_phase(idx))
            self.document = loaded
            self.current_path = path
            self.path_label.configure(text=os.path.basename(path))
            self.session_widgets.clear()
            self.summary_widgets.clear()
            self.field_widgets.clear()
            self._show_session()
            self._show_summary()
            self._refresh_phase_list()
            self.notebook.select(self.phases_tab)
            self._select_phase(0)
        except (OSError, json.JSONDecodeError, ValueError, TypeError) as exc:
            messagebox.showerror("Could not open file", f"Unable to load this prompt log:\n\n{exc}")

    def save_document(self):
        if self.current_path:
            return self._save_to(self.current_path)
        return self.save_as()

    def save_as(self):
        path = filedialog.asksaveasfilename(
            title="Save prompt log",
            defaultextension=".json",
            filetypes=[("JSON files", "*.json"), ("All files", "*.*")]
        )
        if not path:
            return False
        return self._save_to(path)

    def _save_to(self, path):
        self._commit_all()
        try:
            # Keep a UTF-8, human-readable JSON file.
            with open(path, "w", encoding="utf-8") as handle:
                json.dump(self.document, handle, ensure_ascii=False, indent=2)
                handle.write("\n")
            self.current_path = path
            self.path_label.configure(text=os.path.basename(path))
            messagebox.showinfo("Saved", f"Prompt log saved to:\n{path}")
            return True
        except (OSError, TypeError, ValueError) as exc:
            messagebox.showerror("Could not save file", f"Unable to save this prompt log:\n\n{exc}")
            return False


if __name__ == "__main__":
    app = PromptLogEditor()
    app._show_summary()
    app.mainloop()
