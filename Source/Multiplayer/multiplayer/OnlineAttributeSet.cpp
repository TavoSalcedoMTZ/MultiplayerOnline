#include "OnlineAttributeSet.h"
#include "Net/UnrealNetwork.h"
#include "GameplayEffectExtension.h" // [S11]
#include "OnlineCharacter.h"        // [S12]

UOnlineAttributeSet::UOnlineAttributeSet()
{
	InitHealth(100.f);
	InitMaxHealth(100.f);
	InitStamina(100.f);
	InitArmor(50.f);
}

void UOnlineAttributeSet::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION_NOTIFY(UOnlineAttributeSet, Health, COND_None, REPNOTIFY_Always);
	DOREPLIFETIME_CONDITION_NOTIFY(UOnlineAttributeSet, MaxHealth, COND_None, REPNOTIFY_Always);
	DOREPLIFETIME_CONDITION_NOTIFY(UOnlineAttributeSet, Stamina, COND_None, REPNOTIFY_Always);
	DOREPLIFETIME_CONDITION_NOTIFY(UOnlineAttributeSet, Armor, COND_None, REPNOTIFY_Always);
}

void UOnlineAttributeSet::OnRep_Health(const FGameplayAttributeData& OldValue)
{
	GAMEPLAYATTRIBUTE_REPNOTIFY(UOnlineAttributeSet, Health, OldValue);
}

void UOnlineAttributeSet::OnRep_MaxHealth(const FGameplayAttributeData& OldValue)
{
	GAMEPLAYATTRIBUTE_REPNOTIFY(UOnlineAttributeSet, MaxHealth, OldValue);
}

void UOnlineAttributeSet::OnRep_Stamina(const FGameplayAttributeData& OldValue)
{
	GAMEPLAYATTRIBUTE_REPNOTIFY(UOnlineAttributeSet, Stamina, OldValue);
}

void UOnlineAttributeSet::OnRep_Armor(const FGameplayAttributeData& OldValue)
{
	GAMEPLAYATTRIBUTE_REPNOTIFY(UOnlineAttributeSet, Armor, OldValue);
}

// [S11] Clamp de la vida después de aplicar el daño
void UOnlineAttributeSet::PostGameplayEffectExecute(const FGameplayEffectModCallbackData& Data)
{
	Super::PostGameplayEffectExecute(Data);

	if (Data.EvaluatedData.Attribute == GetHealthAttribute())
	{
		SetHealth(FMath::Clamp(GetHealth(), 0.0f, GetMaxHealth()));

		// [S12] Detección autoritativa de muerte (esta función solo corre en el servidor)
		if (GetHealth() <= 0.0f)
		{
			AActor* TargetActor = nullptr;
			if (Data.Target.AbilityActorInfo.IsValid() && Data.Target.AbilityActorInfo->AvatarActor.IsValid())
			{
				TargetActor = Data.Target.AbilityActorInfo->AvatarActor.Get();
			}

			if (AOnlineCharacter* TargetCharacter = Cast<AOnlineCharacter>(TargetActor))
			{
				TargetCharacter->HandleDeath();
			}
		}
	}
}

// [S12]
void UOnlineAttributeSet::PreAttributeChange(const FGameplayAttribute& Attribute, float& NewValue)
{
	Super::PreAttributeChange(Attribute, NewValue);

	if (Attribute == GetHealthAttribute())
	{
		NewValue = FMath::Clamp(NewValue, 0.0f, GetMaxHealth());
	}
}
