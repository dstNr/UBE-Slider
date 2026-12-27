Scriptname UBESlider_RaceMenu extends RaceMenuBase

; Papyrus names are case-insensitive: a property named CALLBACK would be shadowed by the event parameter "callback".
String Property UBE_BODY_CALLBACK = "UBESlider_UBEBody" AutoReadOnly

Event OnSliderRequest(Actor player, ActorBase playerBase, Race actorRace, Bool isFemale)
	; RaceMenuBase never flushes the slider buffer after a sliders-only data request, so every such
	; request would send the earlier entries again plus a new one: start from an empty buffer.
	FlushBuffer(BUFFER_SLIDERS)
	If UBESlider.IsSupported()
		Float value = 0.0
		If UBESlider.IsUBE()
			value = 1.0
		EndIf
		AddSlider("UBE Body", CATEGORY_BODY, UBE_BODY_CALLBACK, 0.0, 1.0, 1.0, value)
	EndIf
EndEvent

; RaceMenu may have emptied its list and asked again before a late answer arrives; then both answers get listed.
Function AddSliders(String[] sliders)
	parent.AddSliders(sliders)
	UBESlider.KeepOneSlider(UBE_BODY_CALLBACK)
EndFunction

Event OnSliderChanged(String callback, Float value)
	If callback == UBE_BODY_CALLBACK
		UBESlider.SetUBE(value >= 0.5)
	EndIf
EndEvent
