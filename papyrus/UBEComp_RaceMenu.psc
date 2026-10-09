Scriptname UBEComp_RaceMenu extends RaceMenuBase

String Property CALLBACK = "UBEComp_UBEBody" AutoReadOnly

Event OnSliderRequest(Actor player, ActorBase playerBase, Race actorRace, Bool isFemale)
	If UBEComp.IsSupported()
		; Offset range: RaceMenu also sends the Complexion slider's integer values under this callback.
		Float value = 0.001
		If UBEComp.IsUBE()
			value = 1.001
		EndIf
		AddSlider("UBE Body", CATEGORY_BODY, CALLBACK, 0.001, 1.001, 1.0, value)
	EndIf
EndEvent

Event OnSliderChanged(String callback, Float value)
	If callback == CALLBACK
		UBEComp.SliderChanged(value)
	EndIf
EndEvent
