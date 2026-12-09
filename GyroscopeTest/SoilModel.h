#pragma once

enum class SoilCondition { Dry, Moist, Wet };

// Prediksi model_soil.joblib untuk semua indeks kelembapan bulat 0–100.
constexpr SoilCondition SOIL_BY_INDEX[101] = {
  SoilCondition::Dry, SoilCondition::Dry, SoilCondition::Dry, SoilCondition::Dry, SoilCondition::Dry,
  SoilCondition::Dry, SoilCondition::Dry, SoilCondition::Dry, SoilCondition::Dry, SoilCondition::Dry,
  SoilCondition::Dry, SoilCondition::Dry, SoilCondition::Dry, SoilCondition::Dry, SoilCondition::Dry,
  SoilCondition::Dry, SoilCondition::Dry, SoilCondition::Dry, SoilCondition::Dry, SoilCondition::Dry,
  SoilCondition::Dry, SoilCondition::Dry, SoilCondition::Dry, SoilCondition::Dry, SoilCondition::Dry,
  SoilCondition::Dry, SoilCondition::Dry, SoilCondition::Dry, SoilCondition::Moist, SoilCondition::Moist,
  SoilCondition::Moist, SoilCondition::Moist, SoilCondition::Moist, SoilCondition::Moist, SoilCondition::Moist,
  SoilCondition::Moist, SoilCondition::Moist, SoilCondition::Moist, SoilCondition::Moist, SoilCondition::Moist,
  SoilCondition::Moist, SoilCondition::Moist, SoilCondition::Moist, SoilCondition::Moist, SoilCondition::Moist,
  SoilCondition::Moist, SoilCondition::Moist, SoilCondition::Moist, SoilCondition::Moist, SoilCondition::Moist,
  SoilCondition::Moist, SoilCondition::Moist, SoilCondition::Moist, SoilCondition::Moist, SoilCondition::Moist,
  SoilCondition::Moist, SoilCondition::Moist, SoilCondition::Moist, SoilCondition::Moist, SoilCondition::Moist,
  SoilCondition::Wet, SoilCondition::Wet, SoilCondition::Wet, SoilCondition::Wet, SoilCondition::Wet,
  SoilCondition::Wet, SoilCondition::Wet, SoilCondition::Wet, SoilCondition::Wet, SoilCondition::Wet,
  SoilCondition::Wet, SoilCondition::Wet, SoilCondition::Wet, SoilCondition::Wet, SoilCondition::Wet,
  SoilCondition::Wet, SoilCondition::Wet, SoilCondition::Wet, SoilCondition::Wet, SoilCondition::Wet,
  SoilCondition::Wet, SoilCondition::Wet, SoilCondition::Wet, SoilCondition::Wet, SoilCondition::Wet,
  SoilCondition::Wet, SoilCondition::Wet, SoilCondition::Wet, SoilCondition::Wet, SoilCondition::Wet,
  SoilCondition::Wet, SoilCondition::Wet, SoilCondition::Wet, SoilCondition::Wet, SoilCondition::Wet,
  SoilCondition::Wet, SoilCondition::Wet, SoilCondition::Wet, SoilCondition::Wet, SoilCondition::Wet,
  SoilCondition::Wet
};
