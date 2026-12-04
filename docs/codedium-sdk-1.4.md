# CodeDium SDK 1.4 / Build 104
- Ctrl+D: switch source editor / visual designer (F12 remains the OS power menu).
- Drag palette items onto the component list; drag existing items to reorder. Keyboard 1–6 inserts card, progress, input, canvas, note, button. F9 previews; Ctrl+Z undoes a source change. Component properties remain editable in source.
- Four named input slots, up to 64 ASCII bytes each. Click or F4 focuses an input in preview; Enter, Tab or Escape releases focus. showtext NAME, cleartext NAME, textlen NAME INTEGER_NAME access literal data, not shell code.
- One canvas; normalized coordinates 0–1000, up to 24 shapes. Use #ui:canvas=Title, #ui:rect=x|y|width|height|#RRGGBB, #ui:line=x1|y1|x2|y2|#RRGGBB, #ui:circle=cx|cy|radius|#RRGGBB.
- FAPP/1 package cap 8191 bytes. PFS2 and FPK2/CDM2 use separate reserved regions in the validated FalconFS partition, retaining legacy records. A partition without room for the extensions can still read/save legacy-sized records; larger packages may be RAM-only. Old OS versions cannot read new extended records.
- The native browser still requires the real GitHub visual gate. Independent tab-cache checks use a native fixture if GitHub fails; that fallback does not count as GitHub success.
