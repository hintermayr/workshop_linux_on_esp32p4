# Buildroot external tree – ESP32-P4 NoMMU.
# Noch keine eigenen Pakete. Platz für spätere board-spezifische Rezepte.
include $(sort $(wildcard $(BR2_EXTERNAL_ESP32P4_NOMMU_PATH)/package/*/*.mk))
