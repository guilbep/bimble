// The label of every Rust action (`query("actions")`, crates/bimble-viewer/src/ribbon.rs ALL_ACTIONS: 54; then the C
// additions: ISS72's show_all, show_previous), keyed by
// its `name`, and the Rust tabs the ribbon copy has no name for. Rust labels stay English (egui follows, ADR 0048).
// Wording: the reference's (File menu, ribbon, palette) where it shows the command; else plain French in that style.
export const fr = {
  "action.new": "Nouveau modèle…",
  "action.open": "Ouvrir…",
  "action.import_ifc": "Importer un IFC…",
  "action.convert_open": "Convertir en .bimble (modifiable)…",
  "action.share_for_viewing": "Partager pour consulter (.bimbleview)…",
  "action.export_ifc4": "Exporter IFC4…",
  "action.export_ifc2x3": "Exporter IFC2x3…",
  "action.save": "Enregistrer",
  "action.undo": "Annuler",
  "action.redo": "Rétablir",
  "action.place_column": "Poteau",
  "action.place_beam": "Poutre",
  "action.place_wall": "Mur",
  "action.place_slab": "Dalle",
  "action.place_footing": "Semelle", // CONC1
  "action.place_strip_footing": "Semelle filante", // CONC1
  "action.place_raft": "Radier", // CONC1
  "action.place_opening": "Ouverture", // CONC1
  "action.place_sleeve": "Réservation", // CONC1
  "action.measure": "Mesurer",
  "action.sheet_tool_select": "Sélection",
  "action.sheet_tool_text": "Texte",
  "action.sheet_tool_dimension": "Cote",
  "action.section_labels": "Étiquettes de coupe",
  "action.openings": "Ouvertures",
  "action.section_marks": "Marques de coupe",
  "action.slab_levels": "Niveaux",
  "action.edges": "Arêtes",
  "action.hatching": "Hachures",
  "action.orthographic": "Orthogonale",
  "action.section_box": "Zone de coupe",
  "action.box_to_selection": "Boîte sur la sélection", // ISS71: the words of issue #71
  "action.fit": "Tout afficher",
  "keys.effect.orbit_left": "Tourner à gauche (15°)", // NAVCUBE: the navigation's keys (shell/keys.ts NAV_EFFECTS)
  "keys.effect.orbit_right": "Tourner à droite (15°)",
  "keys.effect.orbit_up": "Tourner vers le haut (15°)",
  "keys.effect.orbit_down": "Tourner vers le bas (15°)",
  "keys.effect.pan_left": "Déplacer à gauche",
  "keys.effect.pan_right": "Déplacer à droite",
  "keys.effect.pan_up": "Déplacer vers le haut",
  "keys.effect.pan_down": "Déplacer vers le bas",
  "keys.effect.zoom_in": "Zoom avant",
  "keys.effect.zoom_out": "Zoom arrière",
  "keys.effect.home_view": "Vue d'accueil",
  "keys.effect.walk": "Mode marche (W A S D, Q E ; Échap quitte)",
  "keys.effect.delete": "Supprimer la sélection",
  "keys.effect.escape": "Annuler, quitter",
  "keys.effect.palette": "Palette de commandes",
  "keys.title": "Raccourcis clavier",
  "keys.walkNote": "Mode marche (G) : W S avancer, reculer ; A D de côté ; Q E descendre, monter ; glisser : regarder ; molette : vitesse ; Maj ×4, Alt (ou Ctrl) ×¼ — dans un navigateur, Ctrl + W ferme l'onglet : utilisez Alt. Les autres raccourcis lettres sont suspendus ; Échap ou G quitte.",
  "keys.typingNote": "Aucun raccourci ne s'applique pendant la saisie dans un champ (sauf Échap et Ctrl K).",
  "action.top": "Dessus",
  "action.on_paper": "Exporter la vue… (PDF, SVG)",
  "action.new_sheet": "Nouvelle feuille",
  "action.close_sheet": "Fermer la feuille",
  "action.link_model": "Insérer un lien",
  "action.link_folder": "Lier un dossier",
  "action.link_dxf": "Lier un DXF…",
  "action.link_pdf": "Lier un PDF…",
  "action.manage_links": "Gestion des liens",
  "action.hide_now": "Masquer",
  "action.isolate_now": "Isoler",
  "action.hide_in_view": "Masquer dans la vue",
  "action.isolate_in_view": "Isoler dans la vue",
  "action.unhide": "Afficher",
  "action.reveal_hidden": "Afficher masqués",
  "action.shared_folder": "Dossier partagé",
  "action.synchronize": "Synchroniser",
  "action.home": "Accueil",
  "action.standards": "Standards graphiques",
  "action.project": "Informations sur le projet",
  "action.materials": "Matériaux",
  "action.history": "Historique…",
  "action.settings": "Réglages…",
  "action.about": "À propos de Bimble…",
  "action.paper_view": "Sur papier",
  "action.clear_temporary": "Tout réafficher (masqués pour l'instant)",
  "action.show_all_in_view": "Tout afficher dans la vue",
  "action.show_all": "Tout réafficher", // ISS72
  "action.show_previous": "Affichage précédent", // ISS72
  "action.show_base_point": "Point de base du projet", // SETOUT
  "action.show_survey_point": "Point topographique", // SETOUT
  "action.view_true_north": "Nord géo. / projet", // SETOUT
  "action.reference_planes": "Plan de référence par trois points", // WAVE1B
  "action.place_grid_axis": "Placer : axe de trame", // WAVE1B (A2)
  "action.new_view": "Nouvelle vue…", // VIEWSHEET
  "action.draw_section": "Coupe", // VIEWSHEET
  "action.sheet_place_view": "Placer une vue…", // VIEWSHEET
  "action.sheet_revision": "Indice de la feuille…", // VIEWSHEET
  "action.new_quantities": "Nouveau métré…", // QTY1
  "action.quantity_columns": "Colonnes du métré…", // QTY1
  "action.quantities_by_material": "Métré par matériau", // QTY1
  "actionTab.Model": "Modèle",
  "actionTab.Manage": "Gérer",
  "actionTab.Quick access": "Accès rapide",
} as const;
export const en: Record<keyof typeof fr, string> = {
  "action.new": "New model…",
  "action.open": "Open…",
  "action.import_ifc": "Import an IFC…",
  "action.convert_open": "Convert to .bimble (editable)…",
  "action.share_for_viewing": "Share for viewing (.bimbleview)…",
  "action.export_ifc4": "Export IFC4…",
  "action.export_ifc2x3": "Export IFC2x3…",
  "action.save": "Save",
  "action.undo": "Undo",
  "action.redo": "Redo",
  "action.place_column": "Column",
  "action.place_beam": "Beam",
  "action.place_wall": "Wall",
  "action.place_slab": "Slab",
  "action.place_footing": "Footing", // CONC1
  "action.place_strip_footing": "Strip footing", // CONC1
  "action.place_raft": "Raft", // CONC1
  "action.place_opening": "Opening", // CONC1
  "action.place_sleeve": "Sleeve", // CONC1
  "action.measure": "Measure",
  "action.sheet_tool_select": "Select",
  "action.sheet_tool_text": "Text",
  "action.sheet_tool_dimension": "Dimension",
  "action.section_labels": "Section labels",
  "action.openings": "Openings",
  "action.section_marks": "Section marks",
  "action.slab_levels": "Levels",
  "action.edges": "Edges",
  "action.hatching": "Hatching",
  "action.orthographic": "Orthographic",
  "action.section_box": "Section box",
  "action.box_to_selection": "Box to selection",
  "action.fit": "Fit all",
  "keys.effect.orbit_left": "Orbit left (15°)", // NAVCUBE
  "keys.effect.orbit_right": "Orbit right (15°)",
  "keys.effect.orbit_up": "Orbit up (15°)",
  "keys.effect.orbit_down": "Orbit down (15°)",
  "keys.effect.pan_left": "Pan left",
  "keys.effect.pan_right": "Pan right",
  "keys.effect.pan_up": "Pan up",
  "keys.effect.pan_down": "Pan down",
  "keys.effect.zoom_in": "Zoom in",
  "keys.effect.zoom_out": "Zoom out",
  "keys.effect.home_view": "Home view",
  "keys.effect.walk": "Walk mode (W A S D, Q E; Esc leaves)",
  "keys.effect.delete": "Delete the selection",
  "keys.effect.escape": "Cancel, leave",
  "keys.effect.palette": "Command palette",
  "keys.title": "Keyboard shortcuts",
  "keys.walkNote": "Walk mode (G): W S forward, back; A D sideways; Q E down, up; drag: look; scroll: speed; Shift x4, Alt (or Ctrl) x1/4 — in a browser Ctrl + W closes the tab: use Alt. The other letter shortcuts are suspended; Esc or G leaves.",
  "keys.typingNote": "No shortcut applies while typing in a field (but Esc and Ctrl K).",
  "action.top": "Top",
  "action.on_paper": "Export view… (PDF, SVG)",
  "action.new_sheet": "New sheet",
  "action.close_sheet": "Close sheet",
  "action.link_model": "Insert a link",
  "action.link_folder": "Link a folder",
  "action.link_dxf": "Link DXF…",
  "action.link_pdf": "Link PDF…",
  "action.manage_links": "Manage links",
  "action.hide_now": "Hide",
  "action.isolate_now": "Isolate",
  "action.hide_in_view": "Hide in view",
  "action.isolate_in_view": "Isolate in view",
  "action.unhide": "Unhide",
  "action.reveal_hidden": "Reveal hidden",
  "action.shared_folder": "Shared folder",
  "action.synchronize": "Synchronize",
  "action.home": "Home",
  "action.standards": "Graphic standards",
  "action.project": "Project information",
  "action.materials": "Materials",
  "action.history": "History…",
  "action.settings": "Settings…",
  "action.about": "About Bimble…",
  "action.paper_view": "On paper",
  "action.clear_temporary": "Show all hidden for now",
  "action.show_all_in_view": "Show all in view",
  "action.show_all": "Show all", // ISS72
  "action.show_previous": "Show previous", // ISS72
  "action.show_base_point": "Project base point", // SETOUT
  "action.show_survey_point": "Survey point", // SETOUT
  "action.view_true_north": "True / project north", // SETOUT
  "action.reference_planes": "Reference plane by three points", // WAVE1B
  "action.place_grid_axis": "Place: grid axis", // WAVE1B (A2)
  "action.new_view": "New view…", // VIEWSHEET
  "action.draw_section": "Section", // VIEWSHEET
  "action.sheet_place_view": "Place view…", // VIEWSHEET
  "action.sheet_revision": "Sheet revision…", // VIEWSHEET
  "action.new_quantities": "New quantities…", // QTY1
  "action.quantity_columns": "Quantity columns…", // QTY1
  "action.quantities_by_material": "Quantities by material", // QTY1
  "actionTab.Model": "Model",
  "actionTab.Manage": "Manage",
  "actionTab.Quick access": "Quick access",
};
