# controlHelp.c - notes

## 1. Words by name

Synths name their controls alike: a Cutoff is a Cutoff. So the words are kept once, by the control's label and the title of the
section (or tab) it stands in, and a panel needs words of its own only for what is its own: a table of `tSynthLibHelp`, given in
`tSynthLibPanelUi.help`, looked in first. By label and not by parameter, because one row covers a control on every oscillator and
layer, and a renumbered parameter cannot take another's words.

## 2. Order

A row for the section beats one for any section, whatever their order; among equals the first that fits is used. The tab's title is
gone by only where the section has no name of its own (none, or a number). A row with
no words (NULL) stops the search, for a label that means something else in that section. A shared row must be true on every
panel; if it is wrong on one, that product's own table says otherwise.

`synthlib_help_button()` is for the buttons most bars have, by what is written on them. `draw_button()` and the panels'
buttons ask it themselves.
