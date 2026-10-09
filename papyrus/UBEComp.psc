Scriptname UBEComp Hidden

; Switches the player between the vanilla and the UBE body. Returns false if the
; current race has no UBE counterpart or UBEComp is disabled.
Bool Function SetUBE(Bool abOn) global native
Bool Function IsUBE() global native
; The RaceMenu slider's raw value (0.001 off, 1.001 on); other values are ignored.
Bool Function SliderChanged(Float afValue) global native
Bool Function IsSupported() global native
