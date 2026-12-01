#pragma once

#include "CoreMinimal.h"
#include "MultiplayerCharacter.h"
#include "AbilitySystemInterface.h"
#include "GameplayEffectTypes.h"          // [S11] FOnAttributeChangeData
#include "OnlineCharacter.generated.h"

class UWeaponComponent;
class UAbilitySystemComponent;
class UGameplayAbility;
class UUserWidget;                        // [S11]

// [S11] Delegado que escucha el HUD (vida / armadura)
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnAttributeChangedSignature, float, NewValue, float, MaxValue);

UCLASS()
class MULTIPLAYER_API AOnlineCharacter : public AMultiplayerCharacter, public IAbilitySystemInterface
{
	GENERATED_BODY()

public:
	AOnlineCharacter();

	virtual UAbilitySystemComponent* GetAbilitySystemComponent() const override;
	virtual void PossessedBy(AController* NewController) override;  // servidor
	virtual void OnRep_PlayerState() override;                      // cliente
	virtual void PawnClientRestart() override;                      // [S11] cliente dueño ya tiene Controller
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override; // [S12] quita el HUD viejo al morir

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Weapon")
	UWeaponComponent* WeaponComp;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Abilities")
	TArray<TSubclassOf<UGameplayAbility>> DefaultAbilities;

	UFUNCTION(BlueprintCallable, Category = "Weapon")
	void Fire();

	UFUNCTION(Server, Reliable)
	void Server_Fire();

	UFUNCTION(BlueprintCallable, Category = "Abilities")
	void StartSprinting();

	UFUNCTION(BlueprintCallable, Category = "Abilities")
	void StopSprinting();

	virtual void SetupPlayerInputComponent(class UInputComponent* PlayerInputComponent) override;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Input")
	class UInputAction* MeleeAction;

	UFUNCTION(BlueprintCallable, Category = "Abilities")
	void DoMelee();

	// ================== [S11] UI reactiva ==================
	UPROPERTY(BlueprintAssignable, Category = "GAS|UI")
	FOnAttributeChangedSignature OnHealthChanged;

	UPROPERTY(BlueprintAssignable, Category = "GAS|UI")
	FOnAttributeChangedSignature OnArmorChanged;

	UFUNCTION(BlueprintCallable, Category = "GAS|UI")
	void BroadcastInitialAttributes();

	// Asigna WBP_PlayerHUD aquí (BP_FirstPersonCharacter > Class Defaults > GAS|UI).
	// El HUD se crea solo, únicamente para el jugador local.
	UPROPERTY(EditDefaultsOnly, Category = "GAS|UI")
	TSubclassOf<UUserWidget> PlayerHUDClass;

	// ================== [S12] Muerte y Respawn ==================
	// Se llama desde UOnlineAttributeSet::PostGameplayEffectExecute (solo servidor)
	UFUNCTION(BlueprintCallable, Category = "Respawn")
	void HandleDeath();

	UFUNCTION(NetMulticast, Reliable)
	void Multicast_OnDeath();

	UFUNCTION(BlueprintPure, Category = "Respawn")
	bool IsDead() const { return bIsDead; }
	// ============================================================

protected:
	void BindAttributeCallbacks(UAbilitySystemComponent* ASC);
	void TryCreatePlayerHUD();

	void HandleHealthChanged(const FOnAttributeChangeData& Data);
	void HandleMaxHealthChanged(const FOnAttributeChangeData& Data);
	void HandleArmorChanged(const FOnAttributeChangeData& Data);

	UPROPERTY()
	TObjectPtr<UUserWidget> PlayerHUD;

	// Evita suscribirse dos veces (OnRep_PlayerState puede llamarse varias veces)
	TWeakObjectPtr<UAbilitySystemComponent> BoundASC;

	// [S12]
	bool bIsDead = false;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Respawn")
	float RespawnDelay = 3.0f;

	FTimerHandle RespawnTimerHandle;

	void RespawnPlayer();
	void ResetAttributesForRespawn();
	// =======================================================

private:
	void InitASC();

	bool bAbilitiesGiven = false;
};
