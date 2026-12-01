#include "GA_Melee.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "Abilities/Tasks/AbilityTask_PlayMontageAndWait.h"
#include "Abilities/Tasks/AbilityTask_WaitGameplayEvent.h"
#include "GameplayEffect.h"
#include "GameplayTagContainer.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "Engine/Engine.h"

UGA_Melee::UGA_Melee()
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::LocalPredicted;

	ActivationOwnedTags.AddTag(FGameplayTag::RequestGameplayTag(FName("State.Combat.InCombat")));
	ActivationBlockedTags.AddTag(FGameplayTag::RequestGameplayTag(FName("State.Status.Dead"))); // [S12]
}

void UGA_Melee::ActivateAbility(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo,
	const FGameplayEventData* TriggerEventData)
{
	if (!CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	// 1) Primero escuchamos el evento del Anim Notify (AN_SendMeleeEvent)
	UAbilityTask_WaitGameplayEvent* EventTask =
		UAbilityTask_WaitGameplayEvent::WaitGameplayEvent(
			this,
			FGameplayTag::RequestGameplayTag(FName("Event.Montage.MeleeHit")),
			nullptr, /*OnlyTriggerOnce*/ true, /*OnlyMatchExact*/ true);

	if (EventTask)
	{
		EventTask->EventReceived.AddDynamic(this, &UGA_Melee::OnEventReceived);
		EventTask->ReadyForActivation();
	}

	// 2) Luego reproducimos el montage
	if (!MeleeMontage)
	{
		// Sin montage: golpea directo para que la habilidad no se quede trabada
		OnEventReceived(FGameplayEventData());
		EndAbility(Handle, ActorInfo, ActivationInfo, true, false);
		return;
	}

	UAbilityTask_PlayMontageAndWait* MontageTask =
		UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(
			this, NAME_None, MeleeMontage, 1.0f, NAME_None, false);

	if (MontageTask)
	{
		MontageTask->OnCompleted.AddDynamic(this, &UGA_Melee::OnMontageCompleted);
		MontageTask->OnBlendOut.AddDynamic(this, &UGA_Melee::OnMontageCompleted);
		MontageTask->OnInterrupted.AddDynamic(this, &UGA_Melee::OnMontageInterrupted);
		MontageTask->OnCancelled.AddDynamic(this, &UGA_Melee::OnMontageInterrupted);
		MontageTask->ReadyForActivation();
	}
}

void UGA_Melee::OnMontageCompleted()
{
	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, false);
}

void UGA_Melee::OnMontageInterrupted()
{
	EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, true);
}

void UGA_Melee::OnEventReceived(FGameplayEventData Payload)
{
	// 1. Solo el servidor aplica daño (ExecCalc_Damage)
	if (!HasAuthority(&CurrentActivationInfo)) return;

	AActor* AvatarActor = GetAvatarActorFromActorInfo();
	UAbilitySystemComponent* SourceASC = GetAbilitySystemComponentFromActorInfo();
	if (!AvatarActor || !SourceASC || !DamageEffectClass)
	{
		if (GEngine && !DamageEffectClass)
		{
			GEngine->AddOnScreenDebugMessage(-1, 3.f, FColor::Red, TEXT("GA_Melee: falta asignar DamageEffectClass"));
		}
		return;
	}

	// 2. Origen y dirección del golpe
	FVector StartLocation;
	FRotator ViewRotation;
	AvatarActor->GetActorEyesViewPoint(StartLocation, ViewRotation);
	const FVector EndLocation = StartLocation + (ViewRotation.Vector() * MeleeRange);

	// 3. Sphere Sweep contra Pawns (cápsula / mesh del otro jugador)
	TArray<FHitResult> Hits;
	FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(MeleeSweep), false, AvatarActor);
	FCollisionObjectQueryParams ObjectParams;
	ObjectParams.AddObjectTypesToQuery(ECC_Pawn);

	GetWorld()->SweepMultiByObjectType(
		Hits, StartLocation, EndLocation, FQuat::Identity,
		ObjectParams, FCollisionShape::MakeSphere(MeleeRadius), QueryParams);

	const FHitResult* ValidHit = nullptr;
	UAbilitySystemComponent* TargetASC = nullptr;
	for (const FHitResult& Hit : Hits)
	{
		AActor* HitActor = Hit.GetActor();
		if (!HitActor || HitActor == AvatarActor) continue;

		UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(HitActor);
		if (ASC && ASC != SourceASC)
		{
			ValidHit = &Hit;
			TargetASC = ASC;
			break;
		}
	}

	// Debug (se ve en la ventana del servidor)
	DrawDebugSphere(GetWorld(), ValidHit ? ValidHit->ImpactPoint : EndLocation,
		MeleeRadius, 12, ValidHit ? FColor::Green : FColor::Red, false, 1.5f);

	// 4. Aplicar el GE con SetByCaller -> ExecCalc_Damage.
	//    El HitResult viaja en el contexto, y el Gameplay Cue del GE
	//    pone partículas + sonido en TODOS los clientes.
	if (ValidHit && TargetASC)
	{
		FGameplayEffectContextHandle EffectContext = SourceASC->MakeEffectContext();
		EffectContext.AddSourceObject(AvatarActor);
		EffectContext.AddHitResult(*ValidHit);

		FGameplayEffectSpecHandle SpecHandle =
			SourceASC->MakeOutgoingSpec(DamageEffectClass, GetAbilityLevel(), EffectContext);

		if (SpecHandle.IsValid())
		{
			SpecHandle.Data->SetSetByCallerMagnitude(
				FGameplayTag::RequestGameplayTag(FName("Data.Damage")), MeleeDamage);

			SourceASC->ApplyGameplayEffectSpecToTarget(*SpecHandle.Data.Get(), TargetASC);
		}
	}
}
