#include "GA_Shoot.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "GameplayEffect.h"
#include "GameplayTagContainer.h"
#include "WeaponComponent.h"
#include "WeaponData.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"

UGA_Shoot::UGA_Shoot()
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::LocalPredicted;

	// Muerto = no puede disparar
	ActivationBlockedTags.AddTag(FGameplayTag::RequestGameplayTag(FName("State.Status.Dead")));
}

void UGA_Shoot::ActivateAbility(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo,
	const FGameplayEventData* TriggerEventData)
{
	if (!CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	AActor* AvatarActor = ActorInfo ? ActorInfo->AvatarActor.Get() : nullptr;
	if (!AvatarActor)
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	UWeaponComponent* WeaponComp = AvatarActor->FindComponentByClass<UWeaponComponent>();
	UWeaponData* WeaponData = WeaponComp ? WeaponComp->GetWeaponData() : nullptr;
	if (!WeaponComp || !WeaponData)
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	// Trazo y daño: solo en el servidor (autoridad)
	if (HasAuthority(&ActivationInfo))
	{
		FVector Origin;
		FRotator ViewRotation;
		AvatarActor->GetActorEyesViewPoint(Origin, ViewRotation);
		if (Origin.IsZero())
		{
			Origin = AvatarActor->GetActorLocation();
			ViewRotation = AvatarActor->GetActorRotation();
		}

		const FVector Direction = ViewRotation.Vector();
		const FVector EndLocation = Origin + (Direction * WeaponData->Range);

		FHitResult HitResult;
		FCollisionQueryParams QueryParams;
		QueryParams.AddIgnoredActor(AvatarActor);

		const bool bHit = GetWorld()->LineTraceSingleByChannel(
			HitResult, Origin, EndLocation, ECC_Visibility, QueryParams);

		// Debug: rojo = no pegó, verde = pegó
		DrawDebugLine(GetWorld(), Origin, bHit ? HitResult.ImpactPoint : EndLocation,
			bHit ? FColor::Green : FColor::Red, false, 2.0f, 0, 1.0f);

		AActor* TargetActor = bHit ? HitResult.GetActor() : nullptr;
		UAbilitySystemComponent* SourceASC = GetAbilitySystemComponentFromActorInfo();
		UAbilitySystemComponent* TargetASC = TargetActor
			? UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(TargetActor) : nullptr;
		TSubclassOf<UGameplayEffect> DamageEffectClass = WeaponComp->GetDamageEffectClass();

		if (SourceASC && TargetASC && DamageEffectClass)
		{
			FGameplayEffectContextHandle EffectContext = SourceASC->MakeEffectContext();
			EffectContext.AddSourceObject(WeaponComp);
			EffectContext.AddHitResult(HitResult);

			FGameplayEffectSpecHandle SpecHandle =
				SourceASC->MakeOutgoingSpec(DamageEffectClass, GetAbilityLevel(), EffectContext);
			if (SpecHandle.IsValid())
			{
				SpecHandle.Data->SetSetByCallerMagnitude(
					FGameplayTag::RequestGameplayTag(FName("Data.Damage")),
					WeaponData->BaseDamage);

				SourceASC->ApplyGameplayEffectSpecToTarget(*SpecHandle.Data.Get(), TargetASC);
			}
		}
	}

	EndAbility(Handle, ActorInfo, ActivationInfo, true, false);
}
