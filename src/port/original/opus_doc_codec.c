#include <stdint.h>
#include <string.h>

#include "word.h"
DEBUGASSERTSZ
#include "file.h"
#include "opus_doc_codec.h"

#pragma pack(push, 1)
struct OpusWin16Fib {
	uint16_t wIdent, nFib, nProduct, nLocale;
	uint16_t pnNext, flags, nFibBack, rgwSpare0[5];
	uint32_t fcMin, fcMac, cbMac;
	uint32_t fcSpare0, fcSpare1, fcSpare2, fcSpare3;
	uint32_t ccpText, ccpFtn, ccpHdd, ccpMcr, ccpAtn;
	uint32_t ccpSpare0, ccpSpare1, ccpSpare2, ccpSpare3;
	uint32_t fcStshfOrig; uint16_t cbStshfOrig;
	uint32_t fcStshf; uint16_t cbStshf;
	uint32_t fcPlcffndRef; uint16_t cbPlcffndRef;
	uint32_t fcPlcffndTxt; uint16_t cbPlcffndTxt;
	uint32_t fcPlcfandRef; uint16_t cbPlcfandRef;
	uint32_t fcPlcfandTxt; uint16_t cbPlcfandTxt;
	uint32_t fcPlcfsed; uint16_t cbPlcfsed;
	uint32_t fcPlcfpgd; uint16_t cbPlcfpgd;
	uint32_t fcPlcfphe; uint16_t cbPlcfphe;
	uint32_t fcSttbfglsy; uint16_t cbSttbfglsy;
	uint32_t fcPlcfglsy; uint16_t cbPlcfglsy;
	uint32_t fcPlcfhdd; uint16_t cbPlcfhdd;
	uint32_t fcPlcfbteChpx; uint16_t cbPlcfbteChpx;
	uint32_t fcPlcfbtePapx; uint16_t cbPlcfbtePapx;
	uint32_t fcPlcfsea; uint16_t cbPlcfsea;
	uint32_t fcSttbfffn; uint16_t cbSttbfffn;
	uint32_t fcPlcffldMom; uint16_t cbPlcffldMom;
	uint32_t fcPlcffldHdr; uint16_t cbPlcffldHdr;
	uint32_t fcPlcffldFtn; uint16_t cbPlcffldFtn;
	uint32_t fcPlcffldAtn; uint16_t cbPlcffldAtn;
	uint32_t fcPlcffldMcr; uint16_t cbPlcffldMcr;
	uint32_t fcSttbfbkmk; uint16_t cbSttbfbkmk;
	uint32_t fcPlcfbkf; uint16_t cbPlcfbkf;
	uint32_t fcPlcfbkl; uint16_t cbPlcfbkl;
	uint32_t fcCmds; uint16_t cbCmds;
	uint32_t fcPlcmcr; uint16_t cbPlcmcr;
	uint32_t fcSttbfmcr; uint16_t cbSttbfmcr;
	uint32_t fcPrEnv; uint16_t cbPrEnv;
	uint32_t fcWss; uint16_t cbWss;
	uint32_t fcDop; uint16_t cbDop;
	uint32_t fcSttbfAssoc; uint16_t cbSttbfAssoc;
	uint32_t fcClx; uint16_t cbClx;
	uint32_t fcPlcfpgdFtn; uint16_t cbPlcfpgdFtn;
	uint32_t fcSpare4; uint16_t cbSpare4;
	uint32_t fcSpare5; uint16_t cbSpare5;
	uint32_t fcSpare6; uint16_t cbSpare6;
	int16_t wSpare4;
	uint16_t pnChpFirst, pnPapFirst, cpnBteChp, cpnBtePap;
};
#pragma pack(pop)

typedef char OpusWin16FibSizeCheck[
	(sizeof(struct OpusWin16Fib) == OPUS_WIN16_FIB_SIZE) ? 1 : -1];

static int FibMagic(uint16_t ident)
{
	return ident == wMagic || ident == wMagicPmWord;
}

static uint16_t ReadU16Le(const unsigned char *p)
{
	return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint32_t ReadU32Le(const unsigned char *p)
{
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
		((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int16_t ReadS16Le(const unsigned char *p)
{
	return (int16_t)ReadU16Le(p);
}

int OpusDecodeLegacyMathLayout(const void *bytes, size_t byte_count,
		size_t file_size, struct OpusLegacyMathLayout *layout)
{
	const unsigned char *wire = (const unsigned char *)bytes;
	uint32_t fc_mac, ccp_text;
	const uint32_t fc_text = 2u * 128u;

	if (wire == NULL || layout == NULL || byte_count < fc_text + 3 ||
		file_size < fc_text || ReadU16Le(wire) != wMagic ||
		ReadU16Le(wire + 2) != 0)
		return 0;
	fc_mac = ReadU32Le(wire + 14);
	ccp_text = ReadU32Le(wire + 148);
	if (fc_mac <= fc_text || fc_mac > file_size ||
		ccp_text != fc_mac - fc_text)
		return 0;
	/* Formula-demo text begins with the old 0x06 formula marker and box
	   command. This deliberately excludes unrelated nFib==0 artifacts. */
	if (wire[fc_text] != 0x06 || wire[fc_text + 1] != 'x' ||
		wire[fc_text + 2] != 0x06)
		return 0;
	layout->fc_text = fc_text;
	layout->fc_text_limit = fc_mac;
	layout->ccp_text = ccp_text;
	return 1;
}

static int BoundedDosName(const unsigned char *wire, size_t count,
		char *name, size_t capacity)
{
	size_t i, begin = 0, end = count;

	while (begin != end && wire[begin] == 0)
		++begin;
	while (end != 0 && wire[end - 1] == 0)
		--end;
	if (begin == end || end - begin + 1 > capacity)
		return 0;
	for (i = begin; i < end; ++i)
		if (wire[i] < 0x20 || wire[i] > 0x7e)
			return 0;
	memcpy(name, wire + begin, end - begin);
	name[end - begin] = 0;
	return 1;
}

int OpusDecodePcWord3Header(const void *bytes, size_t byte_count,
		size_t file_size, struct OpusPcWord3Header *header)
{
	const unsigned char *wire = (const unsigned char *)bytes;
	struct OpusPcWord3Header decoded;
	size_t i, text_page_limit, file_pages;

	if (wire == NULL || header == NULL ||
		byte_count < OPUS_PCWORD3_HEADER_SIZE ||
		file_size < OPUS_PCWORD3_HEADER_SIZE ||
		ReadU16Le(wire) != OPUS_PCWORD3_MAGIC ||
		wire[4] != 0 || wire[5] != 0xab)
		return 0;
	for (i = 6; i < 14; ++i)
		if (wire[i] != 0)
			return 0;
	decoded.fc_text = OPUS_PCWORD3_HEADER_SIZE;
	decoded.fc_mac = ReadU32Le(wire + 14);
	if (decoded.fc_mac <= decoded.fc_text || decoded.fc_mac > file_size)
		return 0;
	text_page_limit = (decoded.fc_mac + 127u) / 128u;
	file_pages = (file_size + 127u) / 128u;
	for (i = 0; i < 6; ++i)
		{
		decoded.table_pages[i] = ReadU16Le(wire + 18 + i * 2);
		if (decoded.table_pages[i] < text_page_limit ||
			decoded.table_pages[i] > file_pages ||
			(i != 0 && decoded.table_pages[i] < decoded.table_pages[i - 1]))
			return 0;
		}
	if (!BoundedDosName(wire + 30, 32, decoded.style_name,
			sizeof(decoded.style_name)) ||
		!BoundedDosName(wire + 96, 16, decoded.printer_name,
			sizeof(decoded.printer_name)))
		return 0;
	*header = decoded;
	return 1;
}

static int ValidatePcWord3FodPage(const unsigned char *wire,
		size_t byte_count, size_t *run_count)
{
	size_t runs, i, fod_limit;
	uint32_t previous;

	if (run_count != NULL)
		*run_count = 0;
	if (wire == NULL || byte_count < OPUS_PCWORD3_FOD_PAGE_SIZE)
		return 0;
	runs = wire[OPUS_PCWORD3_FOD_PAGE_SIZE - 1];
	fod_limit = 4 + runs * 6;
	if (runs == 0 || fod_limit >= OPUS_PCWORD3_FOD_PAGE_SIZE - 1)
		return 0;
	previous = ReadU32Le(wire);
	for (i = 0; i < runs; ++i)
		{
		const unsigned char *fod = wire + 4 + i * 6;
		uint32_t current = ReadU32Le(fod);
		uint16_t offset = ReadU16Le(fod + 4);
		if (current < previous)
			return 0;
		if (offset != 0xffffu)
			{
			size_t absolute = (size_t)offset + 4;
			size_t property_size;
			if (absolute < fod_limit || absolute >=
					OPUS_PCWORD3_FOD_PAGE_SIZE - 1)
				return 0;
			property_size = wire[absolute];
			if (absolute + 1 + property_size >
					OPUS_PCWORD3_FOD_PAGE_SIZE - 1)
				return 0;
			}
		previous = current;
		}
	if (run_count != NULL)
		*run_count = runs;
	return 1;
}

int OpusDecodePcWord3FodRun(const void *bytes, size_t byte_count,
		size_t run_index, uint32_t *fc_first, uint32_t *fc_limit,
		uint16_t *property_offset, size_t *run_count)
{
	const unsigned char *wire = (const unsigned char *)bytes;
	size_t runs;

	if (!ValidatePcWord3FodPage(wire, byte_count, &runs) ||
		run_index >= runs || fc_first == NULL || fc_limit == NULL ||
		property_offset == NULL)
		return 0;
	*fc_first = run_index == 0 ? ReadU32Le(wire) :
		ReadU32Le(wire + 4 + (run_index - 1) * 6);
	*fc_limit = ReadU32Le(wire + 4 + run_index * 6);
	*property_offset = ReadU16Le(wire + 8 + run_index * 6);
	if (run_count != NULL)
		*run_count = runs;
	return 1;
}

int OpusGetPcWord3FodProperty(const void *bytes, size_t byte_count,
		size_t run_index, const unsigned char **property,
		size_t *property_size)
{
	const unsigned char *wire = (const unsigned char *)bytes;
	uint32_t fc_first, fc_limit;
	uint16_t offset;

	if (property == NULL || property_size == NULL ||
		!OpusDecodePcWord3FodRun(bytes, byte_count, run_index,
			&fc_first, &fc_limit, &offset, NULL))
		return 0;
	if (offset == 0xffffu)
		{
		*property = NULL;
		*property_size = 0;
		return 1;
		}
	offset += 4;
	*property_size = wire[offset];
	*property = wire + offset + 1;
	return 1;
}

int OpusDecodePcWord3Chp(const void *bytes, size_t byte_count,
		struct OpusPcWord3Chp *chp)
{
	const unsigned char *wire = (const unsigned char *)bytes;

	if (chp == NULL || byte_count > 6 || (byte_count != 0 && wire == NULL))
		return 0;
	chp->f_bold = byte_count >= 2 ? wire[1] & 1u : 0;
	chp->f_italic = byte_count >= 2 ? (wire[1] >> 1) & 1u : 0;
	chp->hps = byte_count >= 3 ? wire[2] : 24;
	chp->f_underline = byte_count >= 4 ? wire[3] & 1u : 0;
	return chp->hps != 0;
}

int OpusDecodePcWord3Pap(const void *bytes, size_t byte_count,
		struct OpusPcWord3Pap *pap)
{
	const unsigned char *wire = (const unsigned char *)bytes;

	if (pap == NULL || byte_count > 79 || (byte_count != 0 && wire == NULL))
		return 0;
	pap->jc = byte_count >= 2 ? wire[1] & 3u : 0;
	pap->dxa_right = byte_count >= 6 ? ReadS16Le(wire + 4) : 0;
	pap->dxa_left = byte_count >= 8 ? ReadS16Le(wire + 6) : 0;
	pap->dxa_left_first = byte_count >= 10 ? ReadS16Le(wire + 8) : 0;
	return 1;
}

int OpusDecodeWin16Plcbte(const void *bytes, size_t byte_count,
		int32_t *cps, size_t cp_capacity, uint16_t *pns,
		size_t pn_capacity, size_t *entry_count)
{
	const unsigned char *wire = (const unsigned char *)bytes;
	size_t entries, i, pn_offset;

	if (entry_count != NULL)
		*entry_count = 0;
	if (wire == NULL || byte_count < 4 || (byte_count - 4) % 6 != 0)
		return 0;
	entries = (byte_count - 4) / 6;
	if (cps == NULL || cp_capacity < entries + 1 ||
		(entries != 0 && (pns == NULL || pn_capacity < entries)))
		return 0;
	pn_offset = (entries + 1) * 4;
	for (i = 0; i <= entries; ++i)
		cps[i] = (int32_t)ReadU32Le(wire + i * 4);
	for (i = 0; i < entries; ++i)
		pns[i] = ReadU16Le(wire + pn_offset + i * 2);
	if (entry_count != NULL)
		*entry_count = entries;
	return 1;
}

static int ValidateWin16Fkp(const unsigned char *wire, size_t byte_count,
		size_t *run_count)
{
	size_t runs, i, offset_table;
	uint32_t previous;

	if (run_count != NULL)
		*run_count = 0;
	if (wire == NULL || byte_count < OPUS_WIN16_FKP_SIZE)
		return 0;
	runs = wire[OPUS_WIN16_FKP_SIZE - 1];
	offset_table = (runs + 1) * 4;
	if (runs == 0 || offset_table + runs > OPUS_WIN16_FKP_SIZE - 1)
		return 0;
	previous = ReadU32Le(wire);
	for (i = 1; i <= runs; ++i)
		{
		uint32_t current = ReadU32Le(wire + i * 4);
		if (current < previous)
			return 0;
		previous = current;
		}
	if (run_count != NULL)
		*run_count = runs;
	return 1;
}

int OpusDecodeWin16FkpRun(const void *bytes, size_t byte_count,
		size_t run_index, int32_t *fc_first, int32_t *fc_limit,
		uint16_t *property_offset, size_t *run_count)
{
	const unsigned char *wire = (const unsigned char *)bytes;
	size_t runs, offset_table;
	uint16_t property;

	if (!ValidateWin16Fkp(wire, byte_count, &runs) || run_index >= runs ||
		fc_first == NULL || fc_limit == NULL || property_offset == NULL)
		return 0;
	offset_table = (runs + 1) * 4;
	property = (uint16_t)wire[offset_table + run_index] << 1;
	if (property != 0 && property >= OPUS_WIN16_FKP_SIZE - 1)
		return 0;
	*fc_first = (int32_t)ReadU32Le(wire + run_index * 4);
	*fc_limit = (int32_t)ReadU32Le(wire + (run_index + 1) * 4);
	*property_offset = property;
	if (run_count != NULL)
		*run_count = runs;
	return 1;
}

int OpusGetWin16FkpProperty(const void *bytes, size_t byte_count,
		size_t run_index, int size_is_words,
		const unsigned char **property, size_t *property_size)
{
	const unsigned char *wire = (const unsigned char *)bytes;
	int32_t fc_first, fc_limit;
	uint16_t offset;
	size_t payload_size;

	if (property == NULL || property_size == NULL ||
		!OpusDecodeWin16FkpRun(bytes, byte_count, run_index,
			&fc_first, &fc_limit, &offset, NULL))
		return 0;
	if (offset == 0)
		{
		*property = NULL;
		*property_size = 0;
		return 1;
		}
	payload_size = wire[offset];
	if (size_is_words)
		payload_size *= 2;
	/* Byte 511 is crun and is never part of a property record. */
	if ((size_t)offset + 1 + payload_size > OPUS_WIN16_FKP_SIZE - 1)
		return 0;
	*property = wire + offset + 1;
	*property_size = payload_size;
	return 1;
}

int OpusDecodeWin16Chpx(const void *bytes, size_t byte_count,
		struct OpusWin16Chp *chp)
{
	const unsigned char *wire = (const unsigned char *)bytes;
	unsigned value;

	if (chp == NULL || byte_count > OPUS_WIN16_CHP_SIZE ||
		(byte_count != 0 && wire == NULL))
		return 0;
	memset(chp, 0, sizeof(*chp));
	if (byte_count >= 1)
		{
		value = wire[0];
		chp->f_bold = value & 1u;
		chp->f_italic = (value >> 1) & 1u;
		chp->f_strike = (value >> 2) & 1u;
		chp->f_outline = (value >> 3) & 1u;
		chp->f_fld_vanish = (value >> 4) & 1u;
		chp->f_small_caps = (value >> 5) & 1u;
		chp->f_caps = (value >> 6) & 1u;
		chp->f_vanish = (value >> 7) & 1u;
		}
	if (byte_count >= 2)
		{
		value = wire[1];
		chp->f_rmark = value & 1u;
		chp->f_spec = (value >> 1) & 1u;
		chp->fs_ico = (value >> 2) & 1u;
		chp->fs_ftc = (value >> 3) & 1u;
		chp->fs_hps = (value >> 4) & 1u;
		chp->fs_kul = (value >> 5) & 1u;
		chp->fs_pos = (value >> 6) & 1u;
		chp->fs_space = (value >> 7) & 1u;
		}
	if (byte_count >= 4) chp->ftc = ReadU16Le(wire + 2);
	if (byte_count >= 5) chp->hps = wire[4];
	if (byte_count >= 6) chp->hps_pos = wire[5];
	if (byte_count >= 7)
		{
		value = wire[6] & 0x3fu;
		chp->qps_space = (int8_t)((value & 0x20u) ? value - 0x40u : value);
		}
	if (byte_count >= 8)
		{
		chp->ico = wire[7] & 0x0fu;
		chp->kul = (wire[7] >> 4) & 7u;
		chp->f_sys_vanish = wire[7] >> 7;
		}
	if (byte_count >= 12) chp->fc_pic = (int32_t)ReadU32Le(wire + 8);
	return 1;
}

int OpusDecodeWin16Phe(const void *bytes, size_t byte_count,
		struct OpusWin16Phe *phe)
{
	const unsigned char *wire = (const unsigned char *)bytes;

	if (wire == NULL || phe == NULL || byte_count != OPUS_WIN16_PHE_SIZE)
		return 0;
	phe->f_unk = (wire[0] >> 1) & 1u;
	phe->f_diff_lines = (wire[0] >> 2) & 1u;
	phe->cl_mac = wire[1];
	phe->dxa_col = (int16_t)ReadU16Le(wire + 2);
	phe->dyl_line = ReadU16Le(wire + 4);
	return 1;
}

int OpusDecodeWin16Plcfsed(const void *bytes, size_t byte_count,
		int32_t *cps, size_t cp_capacity, struct OpusWin16Sed *seds,
		size_t sed_capacity, size_t *entry_count)
{
	const unsigned char *wire = (const unsigned char *)bytes;
	size_t entries, records_offset, i;
	int32_t previous;

	if (entry_count != NULL)
		*entry_count = 0;
	/* cbTotal = (iMac + 1) * sizeof(CP32) + iMac * 6. */
	if (wire == NULL || byte_count < 4 || (byte_count - 4) % 10 != 0)
		return 0;
	entries = (byte_count - 4) / 10;
	if (cps == NULL || cp_capacity < entries + 1 ||
		(entries != 0 && (seds == NULL || sed_capacity < entries)))
		return 0;
	records_offset = (entries + 1) * 4;
	previous = (int32_t)ReadU32Le(wire);
	cps[0] = previous;
	for (i = 1; i <= entries; ++i)
		{
		int32_t current = (int32_t)ReadU32Le(wire + i * 4);
		if (current < previous)
			return 0;
		cps[i] = current;
		previous = current;
		}
	for (i = 0; i < entries; ++i)
		{
		const unsigned char *record = wire + records_offset + i * 6;
		uint16_t flags = ReadU16Le(record);
		seds[i].flags_and_fn = flags;
		seds[i].f_spare = (uint8_t)(flags & 1u);
		seds[i].f_unk = (uint8_t)((flags >> 1) & 1u);
		seds[i].fn = (uint16_t)(flags >> 2);
		seds[i].fc_sepx = (int32_t)ReadU32Le(record + 2);
		}
	if (entry_count != NULL)
		*entry_count = entries;
	return 1;
}

int OpusDecodeWin16Plcfpgd(const void *bytes, size_t byte_count,
		int32_t *cps, size_t cp_capacity, struct OpusWin16Pgd *pgds,
		size_t pgd_capacity, size_t *entry_count)
{
	const unsigned char *wire = (const unsigned char *)bytes;
	size_t entries, records_offset, i;
	int32_t previous;

	if (entry_count != NULL)
		*entry_count = 0;
	/* cbTotal = (iMac + 1) * CP32 + iMac * 10 = 4 + 14*iMac. */
	if (wire == NULL || byte_count < 4 || (byte_count - 4) % 14 != 0)
		return 0;
	entries = (byte_count - 4) / 14;
	if (cps == NULL || cp_capacity < entries + 1 ||
		(entries != 0 && (pgds == NULL || pgd_capacity < entries)))
		return 0;
	records_offset = (entries + 1) * 4;
	previous = (int32_t)ReadU32Le(wire);
	cps[0] = previous;
	for (i = 1; i <= entries; ++i)
		{
		int32_t current = (int32_t)ReadU32Le(wire + i * 4);
		if (current < previous)
			return 0;
		cps[i] = current;
		previous = current;
		}
	for (i = 0; i < entries; ++i)
		{
		const unsigned char *record = wire + records_offset + i * 10;
		uint16_t flags = ReadU16Le(record);
		pgds[i].flags = flags;
		pgds[i].f_continue = (uint8_t)(flags & 1u);
		pgds[i].f_unk = (uint8_t)((flags >> 1) & 1u);
		pgds[i].f_right = (uint8_t)((flags >> 3) & 1u);
		pgds[i].f_pgn_restart = (uint8_t)((flags >> 4) & 1u);
		pgds[i].f_empty_page = (uint8_t)((flags >> 5) & 1u);
		pgds[i].f_all_ftn = (uint8_t)((flags >> 6) & 1u);
		pgds[i].f_ghost = (uint8_t)((flags >> 5) & 3u);
		pgds[i].bkc = (uint8_t)(flags >> 8);
		pgds[i].lnn = ReadU16Le(record + 2);
		pgds[i].cl = (int16_t)ReadU16Le(record + 4);
		pgds[i].pgn = ReadU16Le(record + 6);
		pgds[i].dcp_depend = (int16_t)ReadU16Le(record + 8);
		}
	if (entry_count != NULL)
		*entry_count = entries;
	return 1;
}

int OpusDecodeWin16PlcHeader(const void *bytes, size_t byte_count,
		size_t record_size, int32_t *cps, size_t cp_capacity,
		const unsigned char **records, size_t *entry_count)
{
	const unsigned char *wire = (const unsigned char *)bytes;
	size_t stride, entries, i;
	int32_t previous;

	if (records != NULL)
		*records = NULL;
	if (entry_count != NULL)
		*entry_count = 0;
	if (wire == NULL || cps == NULL || byte_count < 4 ||
		record_size > (size_t)-1 - 4)
		return 0;
	stride = 4 + record_size;
	if ((byte_count - 4) % stride != 0)
		return 0;
	entries = (byte_count - 4) / stride;
	if (cp_capacity < entries + 1)
		return 0;
	previous = (int32_t)ReadU32Le(wire);
	cps[0] = previous;
	for (i = 1; i <= entries; ++i)
		{
		int32_t current = (int32_t)ReadU32Le(wire + i * 4);
		if (current < previous)
			return 0;
		cps[i] = current;
		previous = current;
		}
	if (records != NULL)
		*records = wire + (entries + 1) * 4;
	if (entry_count != NULL)
		*entry_count = entries;
	return 1;
}

int OpusDecodeWin16Plcffld(const void *bytes, size_t byte_count,
		int32_t *cps, size_t cp_capacity, struct OpusWin16Fld *flds,
		size_t fld_capacity, size_t *entry_count)
{
	const unsigned char *records;
	size_t entries, i;

	if (entry_count != NULL)
		*entry_count = 0;
	if (!OpusDecodeWin16PlcHeader(bytes, byte_count, 2, cps, cp_capacity,
			&records, &entries) ||
		(entries != 0 && (flds == NULL || fld_capacity < entries)))
		return 0;
	for (i = 0; i < entries; ++i)
		{
		uint8_t character = records[i * 2];
		uint8_t data = records[i * 2 + 1];
		flds[i].raw_character = character;
		flds[i].ch = character & 0x7fu;
		flds[i].f_dirty = character >> 7;
		flds[i].data = data;
		flds[i].f_differ = data & 1u;
		flds[i].f_result_dirty = (data >> 2) & 1u;
		flds[i].f_result_edited = (data >> 3) & 1u;
		flds[i].f_locked = (data >> 4) & 1u;
		flds[i].f_private_result = (data >> 5) & 1u;
		flds[i].f_nested = (data >> 6) & 1u;
		}
	if (entry_count != NULL)
		*entry_count = entries;
	return 1;
}

int OpusDecodeWin16Plcfbkf(const void *bytes, size_t byte_count,
		int32_t *cps, size_t cp_capacity, struct OpusWin16Bkf *bkfs,
		size_t bkf_capacity, size_t *entry_count)
{
	const unsigned char *records;
	size_t entries, i;

	if (entry_count != NULL)
		*entry_count = 0;
	if (!OpusDecodeWin16PlcHeader(bytes, byte_count, 2, cps, cp_capacity,
			&records, &entries) ||
		(entries != 0 && (bkfs == NULL || bkf_capacity < entries)))
		return 0;
	for (i = 0; i < entries; ++i)
		bkfs[i].ibkl = (int16_t)ReadU16Le(records + i * 2);
	if (entry_count != NULL)
		*entry_count = entries;
	return 1;
}

int OpusDecodeWin16Clx(const void *bytes, size_t byte_count,
		struct OpusWin16ClxPrc *prcs, size_t prc_capacity,
		int32_t *cps, size_t cp_capacity, struct OpusWin16Pcd *pcds,
		size_t pcd_capacity, size_t *prc_count, size_t *pcd_count)
{
	const unsigned char *wire = (const unsigned char *)bytes;
	size_t offset = 0, cprc = 0, entries, records_offset, i;
	int32_t previous;
	uint16_t plc_size;

	if (prc_count != NULL) *prc_count = 0;
	if (pcd_count != NULL) *pcd_count = 0;
	if (wire == NULL || byte_count < 3)
		return 0;
	while (offset < byte_count && wire[offset] == 1)
		{
		uint16_t payload_size;
		if (byte_count - offset < 3)
			return 0;
		payload_size = ReadU16Le(wire + offset + 1);
		if (payload_size == 0 || payload_size > byte_count - offset - 3 ||
			prcs == NULL || cprc >= prc_capacity)
			return 0;
		prcs[cprc].payload_offset = (uint32_t)(offset + 3);
		prcs[cprc].payload_size = payload_size;
		++cprc;
		offset += 3 + payload_size;
		}
	if (byte_count - offset < 3 || wire[offset] != 2)
		return 0;
	plc_size = ReadU16Le(wire + offset + 1);
	offset += 3;
	if (plc_size != byte_count - offset || plc_size < 4 ||
		(plc_size - 4) % 12 != 0)
		return 0;
	entries = (plc_size - 4) / 12;
	if (cps == NULL || cp_capacity < entries + 1 ||
		(entries != 0 && (pcds == NULL || pcd_capacity < entries)))
		return 0;
	records_offset = offset + (entries + 1) * 4;
	previous = (int32_t)ReadU32Le(wire + offset);
	cps[0] = previous;
	for (i = 1; i <= entries; ++i)
		{
		int32_t current = (int32_t)ReadU32Le(wire + offset + i * 4);
		if (current < previous)
			return 0;
		cps[i] = current;
		previous = current;
		}
	for (i = 0; i < entries; ++i)
		{
		const unsigned char *record = wire + records_offset + i * 8;
		pcds[i].flags = record[0];
		pcds[i].f_no_para_last = record[0] & 1u;
		pcds[i].f_paph_nil = (record[0] >> 1) & 1u;
		pcds[i].fn = record[1];
		pcds[i].fc = (int32_t)ReadU32Le(record + 2);
		pcds[i].prm = ReadU16Le(record + 6);
		/* A complex PRM contains a 15-bit index into the preceding PRCs. */
		if ((pcds[i].prm & 1u) != 0 && (pcds[i].prm >> 1) >= cprc)
			return 0;
		}
	if (prc_count != NULL) *prc_count = cprc;
	if (pcd_count != NULL) *pcd_count = entries;
	return 1;
}

int OpusDecodeWin16MtmTable(const void *bytes, size_t byte_count,
		struct OpusWin16Mtm *records, size_t record_capacity,
		size_t *record_count)
{
	const unsigned char *wire = (const unsigned char *)bytes;
	size_t count, i;

	if (record_count != NULL) *record_count = 0;
	if (wire == NULL || byte_count < 2)
		return 0;
	count = ReadU16Le(wire);
	if (count > (SIZE_MAX - 2) / 4 || byte_count != 2 + count * 4 ||
		(count != 0 && (records == NULL || record_capacity < count)))
		return 0;
	for (i = 0; i < count; ++i)
		{
		uint16_t flags = ReadU16Le(wire + 2 + i * 4);
		records[i].imnu = flags & 0xfu;
		records[i].ibst = (flags >> 4) & 0x1ffu;
		records[i].f_spare = (flags >> 13) & 1u;
		records[i].f_undo = (flags >> 14) & 1u;
		records[i].f_remove = flags >> 15;
		records[i].reference = (int16_t)ReadU16Le(wire + 4 + i * 4);
		}
	if (record_count != NULL) *record_count = count;
	return 1;
}

int OpusDecodeWin16KmeTable(const void *bytes, size_t byte_count,
		struct OpusWin16Kme *records, size_t record_capacity,
		size_t *record_count)
{
	const unsigned char *wire = (const unsigned char *)bytes;
	size_t count, i;

	if (record_count != NULL) *record_count = 0;
	if (wire == NULL || byte_count < 2)
		return 0;
	count = ReadU16Le(wire);
	if (count > (SIZE_MAX - 2) / 4 || byte_count != 2 + count * 4 ||
		(count != 0 && (records == NULL || record_capacity < count)))
		return 0;
	for (i = 0; i < count; ++i)
		{
		uint16_t flags = ReadU16Le(wire + 2 + i * 4);
		records[i].kc = flags & 0xfffu;
		records[i].kt = (flags >> 12) & 7u;
		records[i].reference = (int16_t)ReadU16Le(wire + 4 + i * 4);
		}
	if (record_count != NULL) *record_count = count;
	return 1;
}

int OpusDecodeWin16Sttbf(const void *bytes, size_t byte_count,
		struct OpusWin16SttbfEntry *entries, size_t entry_capacity,
		size_t *entry_count)
{
	const unsigned char *wire = (const unsigned char *)bytes;
	size_t offset, count;

	if (entry_count != NULL)
		*entry_count = 0;
	if (wire == NULL || byte_count < 2 || byte_count > UINT16_MAX ||
		ReadU16Le(wire) != byte_count)
		return 0;
	/* Count and validate the complete table before writing caller output. */
	for (offset = 2, count = 0; offset < byte_count; ++count)
		{
		size_t payload_size = wire[offset++];
		if (payload_size > byte_count - offset)
			return 0;
		offset += payload_size;
		}
	/* NULL output is a validation/count query used by the stream reader. */
	if (entries == NULL)
		{
		if (entry_capacity != 0)
			return 0;
		if (entry_count != NULL)
			*entry_count = count;
		return 1;
		}
	if (entry_capacity < count)
		return 0;
	for (offset = 2, count = 0; offset < byte_count; ++count)
		{
		size_t payload_size = wire[offset++];
		entries[count].offset = (uint16_t)offset;
		entries[count].byte_count = (uint16_t)payload_size;
		offset += payload_size;
		}
	if (entry_count != NULL)
		*entry_count = count;
	return 1;
}

static int ValidateWin16StyleSttbf(const unsigned char *wire,
		size_t byte_count, size_t *table_size, size_t *entry_count)
{
	size_t size, offset, count;

	if (wire == NULL || byte_count < 2)
		return 0;
	size = ReadU16Le(wire);
	if (size < 2 || size > byte_count)
		return 0;
	for (offset = 2, count = 0; offset < size; ++count)
		{
		size_t payload_size = wire[offset++];
		/* Style-rule STTBFs use 0xff as a null entry, not a length. */
		if (payload_size == 0xff)
			continue;
		if (payload_size > size - offset)
			return 0;
		offset += payload_size;
		}
	*table_size = size;
	*entry_count = count;
	return 1;
}

int OpusDecodeWin16StshEstcp(const void *bytes, size_t byte_count,
		struct OpusWin16StshLayout *layout,
		struct OpusWin16Estcp *estcps, size_t estcp_capacity)
{
	const unsigned char *wire = (const unsigned char *)bytes;
	size_t offsets[3], sizes[3], counts[3], offset, count, i;

	if (wire == NULL || layout == NULL || byte_count < 10)
		return 0;
	offset = 2;
	for (i = 0; i < 3; ++i)
		{
		offsets[i] = offset;
		if (!ValidateWin16StyleSttbf(wire + offset, byte_count - offset,
				&sizes[i], &counts[i]))
			return 0;
		offset += sizes[i];
		}
	if (byte_count - offset < 2)
		return 0;
	count = ReadU16Le(wire + offset);
	if (count != counts[0] || count != counts[1] || count != counts[2] ||
		count > (byte_count - offset - 2) / 2 ||
		2 + count * 2 != byte_count - offset ||
		(estcps == NULL && estcp_capacity != 0) ||
		(estcps != NULL && estcp_capacity < count))
		return 0;

	layout->cstc_std = ReadU16Le(wire);
	layout->name_offset = (uint32_t)offsets[0];
	layout->name_size = (uint16_t)sizes[0];
	layout->chpx_offset = (uint32_t)offsets[1];
	layout->chpx_size = (uint16_t)sizes[1];
	layout->papx_offset = (uint32_t)offsets[2];
	layout->papx_size = (uint16_t)sizes[2];
	layout->estcp_offset = (uint32_t)(offset + 2);
	layout->estcp_count = (uint16_t)count;
	for (i = 0; estcps != NULL && i < count; ++i)
		{
		estcps[i].stc_next = wire[offset + 2 + i * 2];
		estcps[i].stc_base = wire[offset + 3 + i * 2];
		}
	return 1;
}

int OpusDecodeWin16Dop(const void *bytes, size_t byte_count,
		struct OpusWin16Dop *dop)
{
	const unsigned char *wire = (const unsigned char *)bytes;
	uint16_t flags;

	if (wire == NULL || dop == NULL || byte_count != OPUS_WIN16_DOP_SIZE)
		return 0;
	memset(dop, 0, sizeof(*dop));

	flags = ReadU16Le(wire + 0);
	dop->view_flags = flags;
	dop->f_facing_pages = (uint8_t)(flags & 1u);
	dop->f_widow_control = (uint8_t)((flags >> 1) & 1u);
	dop->fpc = (uint8_t)((flags >> 5) & 3u);
	dop->f_wide = (uint8_t)((flags >> 7) & 1u);
	dop->grpf_ihdt = (uint8_t)(flags >> 8);

	flags = ReadU16Le(wire + 2);
	dop->footnote_flags = flags;
	dop->f_ftn_restart = (uint8_t)(flags & 1u);
	dop->n_ftn = flags >> 1;

	flags = ReadU16Le(wire + 4);
	dop->revision_flags = flags;
	dop->irm_bar = (uint8_t)flags;
	dop->irm_props = (uint8_t)((flags >> 8) & 0x7fu);
	dop->f_rev_marking = (uint8_t)(flags >> 15);

	flags = ReadU16Le(wire + 6);
	dop->option_flags = flags;
	dop->f_backup = (uint8_t)(flags & 1u);
	dop->f_exact_c_words = (uint8_t)((flags >> 1) & 1u);
	dop->f_pag_hidden = (uint8_t)((flags >> 2) & 1u);
	dop->f_pag_results = (uint8_t)((flags >> 3) & 1u);
	dop->f_lock_atn = (uint8_t)((flags >> 4) & 1u);
	dop->f_mirror_margins = (uint8_t)((flags >> 5) & 1u);
	dop->f_spares = ReadU16Le(wire + 8);

	dop->ya_page = ReadU16Le(wire + 10);
	dop->xa_page = ReadU16Le(wire + 12);
	dop->dya_top = (int16_t)ReadU16Le(wire + 14);
	dop->dxa_left = ReadU16Le(wire + 16);
	dop->dya_bottom = (int16_t)ReadU16Le(wire + 18);
	dop->dxa_right = ReadU16Le(wire + 20);
	dop->dxa_gutter = ReadU16Le(wire + 22);
	dop->dxa_tab = ReadU16Le(wire + 24);
	dop->w_spare = ReadU16Le(wire + 26);
	dop->dxa_hot_z = ReadU16Le(wire + 28);
	dop->rgw_spare[0] = ReadU16Le(wire + 30);
	dop->rgw_spare[1] = ReadU16Le(wire + 32);
	dop->dttm_created = ReadU32Le(wire + 34);
	dop->dttm_revised = ReadU32Le(wire + 38);
	dop->dttm_last_print = ReadU32Le(wire + 42);
	dop->n_revision = (int16_t)ReadU16Le(wire + 46);
	dop->tm_edited = (int32_t)ReadU32Le(wire + 48);
	dop->c_words = (int32_t)ReadU32Le(wire + 52);
	dop->c_ch = (int32_t)ReadU32Le(wire + 56);
	dop->c_pg = (int16_t)ReadU16Le(wire + 60);
	dop->rgw_spare_doc_sum[0] = ReadU16Le(wire + 62);
	dop->rgw_spare_doc_sum[1] = ReadU16Le(wire + 64);
	return 1;
}

int OpusDecodeWin16Wss(const void *bytes, size_t byte_count,
		struct OpusWin16Wss *wss)
{
	const unsigned char *wire = (const unsigned char *)bytes;
	if (wire == NULL || wss == NULL || byte_count != OPUS_WIN16_WSS_SIZE)
		return 0;
	memset(wss, 0, sizeof(*wss));
	wss->selection_flags = ReadU16Le(wire + 0);
	wss->f_forward = wire[2];
	wss->f_ins_end = wire[3];
	wss->cp_first = (int32_t)ReadU32Le(wire + 4);
	wss->cp_limit = (int32_t)ReadU32Le(wire + 8);
	wss->doc = (int16_t)ReadU16Le(wire + 12);
	wss->xp_first = (int16_t)ReadU16Le(wire + 14);
	wss->xp_limit = (int16_t)ReadU16Le(wire + 16);
	wss->cp_anchor = (int32_t)ReadU32Le(wire + 18);
	wss->sty = (int16_t)ReadU16Le(wire + 22);
	wss->itc_opposite_anchor = (int16_t)ReadU16Le(wire + 24);
	wss->cp_anchor_shrink = (int32_t)ReadU32Le(wire + 26);
	return 1;
}

int OpusLooksLikeWin16Fib(const void *bytes, size_t byte_count)
{
	const struct OpusWin16Fib *disk;
	if (bytes == NULL || byte_count < OPUS_WIN16_FIB_SIZE)
		return 0;
	disk = (const struct OpusWin16Fib *)bytes;
	return FibMagic(disk->wIdent) &&
		disk->fcMin >= OPUS_WIN16_FIB_SIZE &&
		(disk->fcMin & 127u) == 0;
}

#define COPY_TO_HOST(name) fib->name = disk.name
#define COPY_LONG_TO_HOST(name) fib->name = (int32_t)disk.name
#define COPY_PAIR_TO_HOST(name) COPY_LONG_TO_HOST(fc##name); COPY_TO_HOST(cb##name)

int OpusDecodeWin16Fib(const void *bytes, size_t byte_count, struct FIB *fib)
{
	struct OpusWin16Fib disk;
	if (fib == NULL || !OpusLooksLikeWin16Fib(bytes, byte_count))
		return 0;
	memcpy(&disk, bytes, sizeof(disk));
	memset(fib, 0, sizeof(*fib));
	COPY_TO_HOST(wIdent); COPY_TO_HOST(nFib); COPY_TO_HOST(nProduct);
	COPY_TO_HOST(nLocale); COPY_TO_HOST(pnNext); COPY_TO_HOST(nFibBack);
	fib->fDot = (disk.flags & 0x0001u) != 0;
	fib->fGlsy = (disk.flags & 0x0002u) != 0;
	fib->fComplex = (disk.flags & 0x0004u) != 0;
	fib->fHasPic = (disk.flags & 0x0008u) != 0;
	fib->cQuickSaves = (disk.flags >> 4) & 0x0fu;
	COPY_LONG_TO_HOST(fcMin); COPY_LONG_TO_HOST(fcMac);
	COPY_LONG_TO_HOST(cbMac); COPY_LONG_TO_HOST(fcSpare0);
	COPY_LONG_TO_HOST(fcSpare1); COPY_LONG_TO_HOST(fcSpare2);
	COPY_LONG_TO_HOST(fcSpare3); COPY_LONG_TO_HOST(ccpText);
	COPY_LONG_TO_HOST(ccpFtn); COPY_LONG_TO_HOST(ccpHdd);
	COPY_LONG_TO_HOST(ccpMcr); COPY_LONG_TO_HOST(ccpAtn);
	COPY_LONG_TO_HOST(ccpSpare0); COPY_LONG_TO_HOST(ccpSpare1);
	COPY_LONG_TO_HOST(ccpSpare2); COPY_LONG_TO_HOST(ccpSpare3);
	COPY_PAIR_TO_HOST(StshfOrig); COPY_PAIR_TO_HOST(Stshf);
	COPY_PAIR_TO_HOST(PlcffndRef); COPY_PAIR_TO_HOST(PlcffndTxt);
	COPY_PAIR_TO_HOST(PlcfandRef); COPY_PAIR_TO_HOST(PlcfandTxt);
	COPY_PAIR_TO_HOST(Plcfsed); COPY_PAIR_TO_HOST(Plcfpgd);
	COPY_PAIR_TO_HOST(Plcfphe); COPY_PAIR_TO_HOST(Sttbfglsy);
	COPY_PAIR_TO_HOST(Plcfglsy); COPY_PAIR_TO_HOST(Plcfhdd);
	COPY_PAIR_TO_HOST(PlcfbteChpx); COPY_PAIR_TO_HOST(PlcfbtePapx);
	COPY_PAIR_TO_HOST(Plcfsea); COPY_PAIR_TO_HOST(Sttbfffn);
	COPY_PAIR_TO_HOST(PlcffldMom); COPY_PAIR_TO_HOST(PlcffldHdr);
	COPY_PAIR_TO_HOST(PlcffldFtn); COPY_PAIR_TO_HOST(PlcffldAtn);
	COPY_PAIR_TO_HOST(PlcffldMcr); COPY_PAIR_TO_HOST(Sttbfbkmk);
	COPY_PAIR_TO_HOST(Plcfbkf); COPY_PAIR_TO_HOST(Plcfbkl);
	COPY_PAIR_TO_HOST(Cmds); COPY_PAIR_TO_HOST(Plcmcr);
	COPY_PAIR_TO_HOST(Sttbfmcr); COPY_PAIR_TO_HOST(PrEnv);
	COPY_PAIR_TO_HOST(Wss); COPY_PAIR_TO_HOST(Dop);
	COPY_PAIR_TO_HOST(SttbfAssoc); COPY_PAIR_TO_HOST(Clx);
	COPY_PAIR_TO_HOST(PlcfpgdFtn); COPY_PAIR_TO_HOST(Spare4);
	COPY_PAIR_TO_HOST(Spare5); COPY_PAIR_TO_HOST(Spare6);
	fib->wSpare4 = disk.wSpare4; COPY_TO_HOST(pnChpFirst);
	COPY_TO_HOST(pnPapFirst); COPY_TO_HOST(cpnBteChp);
	COPY_TO_HOST(cpnBtePap);
	return 1;
}

#undef COPY_TO_HOST
#undef COPY_LONG_TO_HOST
#undef COPY_PAIR_TO_HOST
#define COPY_TO_DISK(name) disk.name = (uint32_t)fib->name
#define COPY_PAIR_TO_DISK(name) COPY_TO_DISK(fc##name); COPY_TO_DISK(cb##name)

int OpusEncodeWin16Fib(const struct FIB *fib, void *bytes, size_t byte_count)
{
	struct OpusWin16Fib disk;
	if (fib == NULL || bytes == NULL || byte_count < sizeof(disk) ||
		!FibMagic((uint16_t)fib->wIdent))
		return 0;
	memset(&disk, 0, sizeof(disk));
	COPY_TO_DISK(wIdent); COPY_TO_DISK(nFib); COPY_TO_DISK(nProduct);
	COPY_TO_DISK(nLocale); COPY_TO_DISK(pnNext); COPY_TO_DISK(nFibBack);
	disk.flags = (fib->fDot ? 0x0001u : 0) |
		(fib->fGlsy ? 0x0002u : 0) | (fib->fComplex ? 0x0004u : 0) |
		(fib->fHasPic ? 0x0008u : 0) | ((fib->cQuickSaves & 0x0f) << 4);
	COPY_TO_DISK(fcMin); COPY_TO_DISK(fcMac); COPY_TO_DISK(cbMac);
	COPY_TO_DISK(fcSpare0); COPY_TO_DISK(fcSpare1); COPY_TO_DISK(fcSpare2);
	COPY_TO_DISK(fcSpare3); COPY_TO_DISK(ccpText); COPY_TO_DISK(ccpFtn);
	COPY_TO_DISK(ccpHdd); COPY_TO_DISK(ccpMcr); COPY_TO_DISK(ccpAtn);
	COPY_TO_DISK(ccpSpare0); COPY_TO_DISK(ccpSpare1);
	COPY_TO_DISK(ccpSpare2); COPY_TO_DISK(ccpSpare3);
	COPY_PAIR_TO_DISK(StshfOrig); COPY_PAIR_TO_DISK(Stshf);
	COPY_PAIR_TO_DISK(PlcffndRef); COPY_PAIR_TO_DISK(PlcffndTxt);
	COPY_PAIR_TO_DISK(PlcfandRef); COPY_PAIR_TO_DISK(PlcfandTxt);
	COPY_PAIR_TO_DISK(Plcfsed); COPY_PAIR_TO_DISK(Plcfpgd);
	COPY_PAIR_TO_DISK(Plcfphe); COPY_PAIR_TO_DISK(Sttbfglsy);
	COPY_PAIR_TO_DISK(Plcfglsy); COPY_PAIR_TO_DISK(Plcfhdd);
	COPY_PAIR_TO_DISK(PlcfbteChpx); COPY_PAIR_TO_DISK(PlcfbtePapx);
	COPY_PAIR_TO_DISK(Plcfsea); COPY_PAIR_TO_DISK(Sttbfffn);
	COPY_PAIR_TO_DISK(PlcffldMom); COPY_PAIR_TO_DISK(PlcffldHdr);
	COPY_PAIR_TO_DISK(PlcffldFtn); COPY_PAIR_TO_DISK(PlcffldAtn);
	COPY_PAIR_TO_DISK(PlcffldMcr); COPY_PAIR_TO_DISK(Sttbfbkmk);
	COPY_PAIR_TO_DISK(Plcfbkf); COPY_PAIR_TO_DISK(Plcfbkl);
	COPY_PAIR_TO_DISK(Cmds); COPY_PAIR_TO_DISK(Plcmcr);
	COPY_PAIR_TO_DISK(Sttbfmcr); COPY_PAIR_TO_DISK(PrEnv);
	COPY_PAIR_TO_DISK(Wss); COPY_PAIR_TO_DISK(Dop);
	COPY_PAIR_TO_DISK(SttbfAssoc); COPY_PAIR_TO_DISK(Clx);
	COPY_PAIR_TO_DISK(PlcfpgdFtn); COPY_PAIR_TO_DISK(Spare4);
	COPY_PAIR_TO_DISK(Spare5); COPY_PAIR_TO_DISK(Spare6);
	COPY_TO_DISK(wSpare4); COPY_TO_DISK(pnChpFirst);
	COPY_TO_DISK(pnPapFirst); COPY_TO_DISK(cpnBteChp);
	COPY_TO_DISK(cpnBtePap);
	memcpy(bytes, &disk, sizeof(disk));
	return 1;
}
