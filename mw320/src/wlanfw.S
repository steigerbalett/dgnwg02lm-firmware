	/* made by tools/wlanfw.py out of the file of the SDK */
	.section .rodata.wlan_fw, "a"
	.balign 16
	.global wlan_fw, wlan_fw_end
wlan_fw:
	.incbin "wlanfw.bin"
wlan_fw_end:
