#include "OnlineHUDWidget.h"
#include "Components/ProgressBar.h"
#include "Components/TextBlock.h"

void UOnlineHUDWidget::SetHealth(float NewValue, float MaxValue)
{
	const float Percent = MaxValue > 0.f ? FMath::Clamp(NewValue / MaxValue, 0.f, 1.f) : 0.f;

	if (ProgressBar_Health)
	{
		ProgressBar_Health->SetPercent(Percent);
	}
	if (Text_Health)
	{
		Text_Health->SetText(FText::FromString(
			FString::Printf(TEXT("%d / %d"), FMath::RoundToInt(NewValue), FMath::RoundToInt(MaxValue))));
	}
}
