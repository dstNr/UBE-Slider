Scriptname UBEComp_RaceMenu extends RaceMenuBase

; Papyrus names are case-insensitive: a property named CALLBACK would be shadowed by the event parameter "callback".
String Property UBE_BODY_CALLBACK = "UBEComp_UBEBody" AutoReadOnly

Event OnSliderRequest(Actor player, ActorBase playerBase, Race actorRace, Bool isFemale)
	If UBEComp.IsSupported()
		Float value = 0.0
		If UBEComp.IsUBE()
			value = 1.0
		EndIf
		AddSlider("UBE Body", CATEGORY_BODY, UBE_BODY_CALLBACK, 0.0, 1.0, 1.0, value)
	EndIf
EndEvent

Event OnSliderChanged(String callback, Float value)
	If callback == UBE_BODY_CALLBACK
		UBEComp.SetUBE(value >= 0.5)
	EndIf
EndEvent
