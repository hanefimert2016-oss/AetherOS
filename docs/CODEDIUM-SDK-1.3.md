# CodeDium SDK 1.3 — native graphical applications

Build 103 adds an opt-in declarative interface to the existing FAPP/1 package format. Existing title/text/button apps use their previous renderer. New apps use one or more of these directives:

| Directive | Values |
| --- | --- |
| #ui:theme= | system, midnight, light |
| #ui:accent= | blue, teal, violet, amber, rose |
| #ui:layout= | grid, stack |
| #ui:badge= | Static text, max 29 ASCII characters |
| #ui:card=Label\|@variable | Numeric card, literal integer or local variable |
| #ui:progress=Label\|@variable\|100 | Progress meter, positive integer maximum |
| #ui:note= | Static note, max 64 characters |

Up to 8 live widgets/notes, 12 interactive buttons, 32 signed integer variables, and 64 bounded repetitions. Use #ui:title= and #ui:text= as before. Widgets read application-local variables on every render; unknown variables display --, progress clamps to 0..100 percent. Responsive grid/stack, dashboard/action/result tabs, mouse controls, and keyboard navigation are native. No arbitrary HTML, CSS, network requests or host code execution.

F9 opens a real in-memory native preview using the same package builder, validator, interpreter and renderer as a launched local app. It does not save or submit the source, and replaces the current local FAPP runner context. F11 twice loads a working Dashboard Studio starter template; Ctrl+Z restores previous editor text. Existing F5, F6, F7, F8 and F10 operations remain available. Tab switches app tabs, arrows select actions/cards, Enter runs the selected action.

See samples/codedium-dashboard.fsh. Press Enter in the initial preview to change the completed-task value and progress from 25 to 50. Changes are local to that app instance.

The 4095-byte FAPP/1 package limit and ASCII source grammar remain. Native C, Python host, and JavaScript relay policy are updated together; production publication endpoints have not been deployed. Tests cover grammar, duplicate directives, quotas, invalid bounds, live variable updates, responsive geometry, previous package format and strict QEMU framebuffer evidence. Native tests are only certified after CI passes.

Base: Build102 commit cbe2e03a45d9dfede969b0b28b2668ef52c66c9b.
