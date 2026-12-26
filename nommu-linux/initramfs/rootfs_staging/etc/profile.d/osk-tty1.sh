# Begrenzt die fbcon-Konsole auf tty1 (Panel) auf den Bereich ÜBER der
# On-Screen-Tastatur: DECSTBM-Scroll-Region oben, damit Konsolentext nicht in
# die Tastatur scrollt. Zeile = 16 px (8x16-Font); Tastatur ab ~330 px = Zeile 20.
if [ "$(tty)" = "/dev/tty1" ]; then
	printf '\033[1;20r\033[20;1H'
fi
