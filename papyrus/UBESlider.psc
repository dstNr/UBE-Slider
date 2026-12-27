Scriptname UBESlider Hidden

; Switches the player between the vanilla and the UBE body. Returns false if the
; current race has no UBE counterpart or UBESlider is disabled.
Bool Function SetUBE(Bool abOn) global native
Bool Function IsUBE() global native
Bool Function IsSupported() global native
; RaceMenu lists a slider once per answer it gets: takes out all entries with this callback but the first.
Function KeepOneSlider(String asCallback) global native
