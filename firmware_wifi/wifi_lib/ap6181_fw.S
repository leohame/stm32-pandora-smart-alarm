.section .rodata
.align 4
.global ap6181_fw_start
.global ap6181_fw_end

ap6181_fw_start:
    .incbin "wifi_lib/ap6181_fw.bin"
ap6181_fw_end:
