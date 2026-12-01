#include "OnlineCharacter.h"
#include "OnlinePlayerState.h"
#include "OnlineAttributeSet.h"              // [S11]
#include "WeaponComponent.h"
#include "AbilitySystemComponent.h"
#include "Abilities/GameplayAbility.h"
#include "GameplayTagContainer.h"
#include "EnhancedInputComponent.h"
#include "InputAction.h"
#include "Components/SkeletalMeshComponent.h" // [S11]
#include "Blueprint/UserWidget.h"            // [S11]
#include "GameFramework/PlayerController.h"  // [S11]
#include "GameFramework/GameModeBase.h"      // [S12]
#include "GameFramework/CharacterMovementComponent.h" // [S12]
#include "Components/CapsuleComponent.h"     // [S12]
#include "Engine/World.h"                    // [S12]
#include "OnlineHUDWidget.h"                // [S12-debug]
#include "Engine/Engine.h"
#include "TimerManager.h"                    // [S12]

AOnlineCharacter::AOnlineCharacter()
{
	WeaponComp = CreateDefaultSubobject<UWeaponComponent>(TEXT("WeaponComp"));

	// [S11] Que las animaciones (y sus Anim Notifies) corran también en el servidor
	// aunque ese mesh no se esté viendo. Sin esto, AN_SendMeleeEvent puede no llegar.
	GetMesh()->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	if (GetFirstPersonMesh())
	{
		GetFirstPersonMesh()->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	}
}

UAbilitySystemComponent* AOnlineCharacter::GetAbilitySystemComponent() const
{
	AOnlinePlayerState* PS = GetPlayerState<AOnlinePlayerState>();
	if (PS)
	{
		return PS->GetAbilitySystemComponent();
	}
	return nullptr;
}

void AOnlineCharacter::PossessedBy(AController* NewController)
{
	Super::PossessedBy(NewController);
	InitASC();
}

void AOnlineCharacter::OnRep_PlayerState()
{
	Super::OnRep_PlayerState();
	InitASC();
}

void AOnlineCharacter::PawnClientRestart()
{
	Super::PawnClientRestart();
	TryCreatePlayerHUD(); // [S11] por si el PlayerState llegó antes que el Controller
}

void AOnlineCharacter::InitASC()
{
	AOnlinePlayerState* PS = GetPlayerState<AOnlinePlayerState>();
	if (!PS)
	{
		return;
	}

	UAbilitySystemComponent* ASC = PS->GetAbilitySystemComponent();
	if (!ASC)
	{
		return;
	}

	ASC->InitAbilityActorInfo(PS, this);

	// [S11] UI reactiva: se ejecuta en servidor (PossessedBy) y cliente (OnRep_PlayerState)
	BindAttributeCallbacks(ASC);
	BroadcastInitialAttributes();
	TryCreatePlayerHUD();

	if (HasAuthority() && !bAbilitiesGiven)
	{
		for (const TSubclassOf<UGameplayAbility>& Ability : DefaultAbilities)
		{
			if (Ability && !ASC->FindAbilitySpecFromClass(Ability)) // [S12] evita duplicados al respawnear
			{
				ASC->GiveAbility(FGameplayAbilitySpec(Ability, 1, INDEX_NONE, this));
			}
		}
		bAbilitiesGiven = true;
	}
}

// ======================= [S11] UI REACTIVA =======================

void AOnlineCharacter::BindAttributeCallbacks(UAbilitySystemComponent* ASC)
{
	if (!ASC || BoundASC.Get() == ASC) return; // ya suscrito
	BoundASC = ASC;

	// 1. Salud
	ASC->GetGameplayAttributeValueChangeDelegate(UOnlineAttributeSet::GetHealthAttribute())
		.AddUObject(this, &AOnlineCharacter::HandleHealthChanged);

	// 2. Salud máxima
	ASC->GetGameplayAttributeValueChangeDelegate(UOnlineAttributeSet::GetMaxHealthAttribute())
		.AddUObject(this, &AOnlineCharacter::HandleMaxHealthChanged);

	// 3. Armadura
	ASC->GetGameplayAttributeValueChangeDelegate(UOnlineAttributeSet::GetArmorAttribute())
		.AddUObject(this, &AOnlineCharacter::HandleArmorChanged);
}

void AOnlineCharacter::HandleHealthChanged(const FOnAttributeChangeData& Data)
{
	const float MaxHealth = BoundASC.IsValid()
		? BoundASC->GetNumericAttribute(UOnlineAttributeSet::GetMaxHealthAttribute())
		: 100.0f;
	if (GEngine && IsLocallyControlled())
	{
		GEngine->AddOnScreenDebugMessage(-1, 3.f, FColor::Yellow,
			FString::Printf(TEXT("[HUD] Vida %.0f / %.0f"), Data.NewValue, MaxHealth));
	}
	OnHealthChanged.Broadcast(Data.NewValue, MaxHealth);
}

void AOnlineCharacter::HandleMaxHealthChanged(const FOnAttributeChangeData& Data)
{
	const float Health = BoundASC.IsValid()
		? BoundASC->GetNumericAttribute(UOnlineAttributeSet::GetHealthAttribute())
		: 0.0f;
	OnHealthChanged.Broadcast(Health, Data.NewValue);
}

void AOnlineCharacter::HandleArmorChanged(const FOnAttributeChangeData& Data)
{
	OnArmorChanged.Broadcast(Data.NewValue, 100.0f);
}

void AOnlineCharacter::BroadcastInitialAttributes()
{
	if (AOnlinePlayerState* OnlinePS = GetPlayerState<AOnlinePlayerState>())
	{
		if (UAbilitySystemComponent* ASC = OnlinePS->GetAbilitySystemComponent())
		{
			const float CurrentHealth = ASC->GetNumericAttribute(UOnlineAttributeSet::GetHealthAttribute());
			const float MaxHealth     = ASC->GetNumericAttribute(UOnlineAttributeSet::GetMaxHealthAttribute());
			const float CurrentArmor  = ASC->GetNumericAttribute(UOnlineAttributeSet::GetArmorAttribute());

			OnHealthChanged.Broadcast(CurrentHealth, MaxHealth);
			OnArmorChanged.Broadcast(CurrentArmor, 100.0f);
		}
	}
}

void AOnlineCharacter::TryCreatePlayerHUD()
{
	if (PlayerHUD || !IsLocallyControlled()) return;
	if (!PlayerHUDClass)
	{
		if (GEngine) GEngine->AddOnScreenDebugMessage(-1, 5.f, FColor::Red, TEXT("[HUD] PlayerHUDClass VACIO en el BP del personaje"));
		return;
	}

	APlayerController* PC = Cast<APlayerController>(GetController());
	AOnlinePlayerState* OnlinePS = GetPlayerState<AOnlinePlayerState>();
	if (!PC || !OnlinePS || !OnlinePS->GetAbilitySystemComponent()) return;

	PlayerHUD = CreateWidget<UUserWidget>(PC, PlayerHUDClass);
	if (GEngine)
	{
		GEngine->AddOnScreenDebugMessage(-1, 5.f, FColor::Cyan,
			FString::Printf(TEXT("[HUD] creado=%d  esOnlineHUDWidget=%d"),
				PlayerHUD != nullptr, Cast<UOnlineHUDWidget>(PlayerHUD) != nullptr));
	}
	if (PlayerHUD)
	{
		// Camino directo por C++ si el WBP hereda de OnlineHUDWidget
		if (UOnlineHUDWidget* CppHUD = Cast<UOnlineHUDWidget>(PlayerHUD))
		{
			OnHealthChanged.AddUniqueDynamic(CppHUD, &UOnlineHUDWidget::SetHealth);
		}
		// Su Event Construct hace los Bind y llama a BroadcastInitialAttributes
		PlayerHUD->AddToViewport();
		BroadcastInitialAttributes();
	}
}

// =================================================================

void AOnlineCharacter::StartSprinting()
{
	if (UAbilitySystemComponent* ASC = GetAbilitySystemComponent())
	{
		FGameplayTagContainer SprintTag;
		SprintTag.AddTag(FGameplayTag::RequestGameplayTag(FName("Ability.Action.Sprint")));
		ASC->TryActivateAbilitiesByTag(SprintTag);
	}
}

void AOnlineCharacter::StopSprinting()
{
	if (UAbilitySystemComponent* ASC = GetAbilitySystemComponent())
	{
		FGameplayTagContainer SprintTag;
		SprintTag.AddTag(FGameplayTag::RequestGameplayTag(FName("Ability.Action.Sprint")));
		ASC->CancelAbilities(&SprintTag);
	}
}

void AOnlineCharacter::Fire()
{
	// [S12] El disparo ahora es una Gameplay Ability (GA_Shoot, LocalPredicted):
	// el cliente la activa y el servidor hace el trazo y aplica el daño.
	if (UAbilitySystemComponent* ASC = GetAbilitySystemComponent())
	{
		FGameplayTagContainer ShootTags;
		ShootTags.AddTag(FGameplayTag::RequestGameplayTag(FName("Ability.Action.Shoot")));
		ASC->TryActivateAbilitiesByTag(ShootTags);
	}
}

void AOnlineCharacter::Server_Fire_Implementation()
{
	// [S12] Ya no se usa: GA_Shoot replica la activación por sí sola.
}

void AOnlineCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);

	if (UEnhancedInputComponent* EIC = Cast<UEnhancedInputComponent>(PlayerInputComponent))
	{
		if (MeleeAction)
		{
			EIC->BindAction(MeleeAction, ETriggerEvent::Started, this, &AOnlineCharacter::DoMelee);
		}
	}
}

void AOnlineCharacter::DoMelee()
{
	if (UAbilitySystemComponent* ASC = GetAbilitySystemComponent())
	{
		FGameplayTagContainer MeleeTags;
		MeleeTags.AddTag(FGameplayTag::RequestGameplayTag(FName("Ability.Action.Melee")));
		ASC->TryActivateAbilitiesByTag(MeleeTags);
	}
}

// ======================= [S12] MUERTE Y RESPAWN =======================

void AOnlineCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (PlayerHUD)
	{
		PlayerHUD->RemoveFromParent();
		PlayerHUD = nullptr;
	}
	Super::EndPlay(EndPlayReason);
}

void AOnlineCharacter::HandleDeath()
{
	if (!HasAuthority() || bIsDead) return;
	bIsDead = true;

	if (UAbilitySystemComponent* ASC = GetAbilitySystemComponent())
	{
		ASC->CancelAllAbilities();
		ASC->AddLooseGameplayTag(FGameplayTag::RequestGameplayTag(FName("State.Status.Dead")));
	}

	Multicast_OnDeath();

	GetWorld()->GetTimerManager().SetTimer(
		RespawnTimerHandle, this, &AOnlineCharacter::RespawnPlayer, RespawnDelay, false);
}

void AOnlineCharacter::Multicast_OnDeath_Implementation()
{
	GetCharacterMovement()->DisableMovement();
	GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);

	GetMesh()->SetCollisionProfileName(TEXT("Ragdoll"));
	GetMesh()->SetSimulatePhysics(true);

	// Los brazos en primera persona no deben quedarse flotando
	if (GetFirstPersonMesh())
	{
		GetFirstPersonMesh()->SetVisibility(false);
	}
}

void AOnlineCharacter::RespawnPlayer()
{
	if (!HasAuthority()) return;

	UWorld* World = GetWorld();
	AController* SavedController = GetController();

	ResetAttributesForRespawn();

	DetachFromControllerPendingDestroy();
	Destroy();

	if (SavedController && World)
	{
		if (AGameModeBase* GM = World->GetAuthGameMode())
		{
			GM->RestartPlayer(SavedController);
		}
	}
}

void AOnlineCharacter::ResetAttributesForRespawn()
{
	// El ASC y el AttributeSet viven en el PlayerState: sobreviven al Pawn muerto,
	// hay que limpiarlos a mano o el jugador reaparece con 0 de vida y bloqueado.
	UAbilitySystemComponent* ASC = GetAbilitySystemComponent();
	if (!ASC) return;

	ASC->RemoveLooseGameplayTag(FGameplayTag::RequestGameplayTag(FName("State.Status.Dead")));

	const float MaxHP = ASC->GetNumericAttribute(UOnlineAttributeSet::GetMaxHealthAttribute());
	ASC->SetNumericAttributeBase(UOnlineAttributeSet::GetHealthAttribute(), MaxHP);
	ASC->SetNumericAttributeBase(UOnlineAttributeSet::GetArmorAttribute(),
		GetDefault<UOnlineAttributeSet>()->GetArmor());
}
