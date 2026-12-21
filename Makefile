# -----------------------------------------------------------------------------
# Makefile - Üretici/Tüketici sistemi ve kilitlenme tespiti
#
#   make                 -> bin/uretici_tuketici derlenir
#   make calistir        -> ödevdeki örnek yapılandırma ile çalıştırır
#   make deneyler        -> 5 deneyi sırayla (her biri 60 sn) çalıştırır,
#                           günlükleri, terminal çıktılarını ve ozet.csv'yi sonuclar/ altına yazar
#   make deneyler SURE=10  -> deneyleri kısa sürede denemek için süreyi ezer
#   make kilitlenme-ornegi -> tampon (OR modeli) kilitlenmesi gösterimi
#   make clean           -> derleme çıktılarını siler
# -----------------------------------------------------------------------------

CC       ?= gcc
CFLAGS   ?= -std=c11 -Wall -Wextra -O2
CPPFLAGS += -D_POSIX_C_SOURCE=200809L -Isrc
LDLIBS   += -pthread

# Windows'ta (MinGW-w64) denerken %llu gibi C99 printf biçimleri için
ifeq ($(OS),Windows_NT)
CPPFLAGS += -D__USE_MINGW_ANSI_STDIO=1
endif

KAYNAKLAR := $(wildcard src/*.c src/common/*.c)
NESNELER  := $(patsubst src/%.c,build/%.o,$(KAYNAKLAR))
BAGIMLILIKLAR := $(NESNELER:.o=.d)
HEDEF     := bin/uretici_tuketici

# make deneyler SURE=10 ile süre ezilebilir (boşsa yapılandırmadaki t:60 kullanılır)
SURE ?=
SURE_SECENEGI := $(if $(SURE),-t $(SURE),)

.PHONY: all calistir deneyler kilitlenme-ornegi clean

all: $(HEDEF)

$(HEDEF): $(NESNELER)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -pthread $^ -o $@ $(LDLIBS)

# -MMD -MP: başlık dosyası değişince ilgili .c dosyaları da yeniden derlensin
build/%.o: src/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) -pthread -MMD -MP -c $< -o $@

-include $(BAGIMLILIKLAR)

calistir: $(HEDEF)
	./$(HEDEF) configs/ornek.txt -v 2

deneyler: $(HEDEF)
	@mkdir -p sonuclar
	@rm -f sonuclar/ozet.csv
	@for d in 1 2 3 4 5; do \
	    echo "================ DENEY $$d ================"; \
	    ./$(HEDEF) configs/deney$$d.txt $(SURE_SECENEGI) -v 1 \
	        -l sonuclar/deney$$d.log -c sonuclar/ozet.csv -g sonuclar/deney$$d.dot \
	        | tee sonuclar/deney$${d}_terminal.txt; \
	done
	@echo "Özet tablo: sonuclar/ozet.csv"

kilitlenme-ornegi: $(HEDEF)
	@mkdir -p sonuclar
	./$(HEDEF) configs/ek_tampon_dongusu.txt -v 1 -l sonuclar/ek_tampon_dongusu.log \
	    -g sonuclar/ek_tampon_dongusu.dot | tee sonuclar/ek_tampon_dongusu_terminal.txt

clean:
	rm -rf build bin gunluk.log
