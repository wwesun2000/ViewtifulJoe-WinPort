# Project Execution Rules (NGC WinPort Template)

1. Never commit `.iso`, `.gcm`, `.nkit.iso`, `main.dol`, `opening.bnr`, BIOS/IPL ROMs, or non-empty `iso_path` config values.
2. Every HLE `case 0x80......:` hook inside game `.text` MUST map to a genuine function entry in `re_data/*symbols*.json`. Run `python tools/ngc_audit.py .` before finalizing milestones.
3. Keep 2D text clamping and viewport fixes synchronized across both `win32_vulkan_host` and `win32_d3d11_host`.
4. Never report headless smoke boots or unit tests as human campaign playthrough verification.
