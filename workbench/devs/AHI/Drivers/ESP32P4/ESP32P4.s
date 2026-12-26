/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Desc: Audio mode of the ESP32-P4 driver.
*/

	FORM_START	AHIM

	CHUNK_START	AUDN
	.asciz		"esp32p4"
	CHUNK_END

	CHUNK_START	AUDM
1:
	LONG2		AHIDB_AudioID,	0x00300001
	LONG2		AHIDB_Volume,	TRUE
	LONG2		AHIDB_Panning,	TRUE
	LONG2		AHIDB_Stereo,	TRUE
	LONG2		AHIDB_HiFi,	FALSE
	LONG2		AHIDB_MultTable,FALSE
	LONG2		AHIDB_Name,	2f-1b
	LONG		TAG_DONE
2:
	.asciz		"ESP32-P4:16 bit stereo++"
	CHUNK_END

	FORM_END

	.END
