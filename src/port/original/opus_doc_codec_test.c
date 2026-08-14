#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "word.h"
DEBUGASSERTSZ
#include "file.h"
#include "opus_doc_codec.h"

static uint16_t U16(const unsigned char *p)
{
	return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static uint32_t U32(const unsigned char *p)
{
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
		((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int Fail(const char *message)
{
	fprintf(stderr, "opus_doc_codec_test: FAIL: %s\n", message);
	return 1;
}

static int ReadFixtureRange(long offset, unsigned char *bytes, size_t count)
{
	FILE *file = fopen(OPUS_README_DOC_PATH, "rb");
	int ok;
	if (file == NULL)
		return 0;
	ok = fseek(file, offset, SEEK_SET) == 0 &&
		fread(bytes, 1, count, file) == count;
	fclose(file);
	return ok;
}

static int ReadPathPrefix(const char *path, unsigned char *bytes,
		size_t count, size_t *file_size)
{
	FILE *file = fopen(path, "rb");
	long length;
	int ok;
	if (file == NULL || fseek(file, 0, SEEK_END) != 0 ||
		(length = ftell(file)) < 0 || fseek(file, 0, SEEK_SET) != 0)
		{
		if (file != NULL) fclose(file);
		return 0;
		}
	ok = fread(bytes, 1, count, file) == count;
	fclose(file);
	if (ok && file_size != NULL) *file_size = (size_t)length;
	return ok;
}

static int ReadPathRange(const char *path, long offset,
		unsigned char *bytes, size_t count)
{
	FILE *file = fopen(path, "rb");
	int ok;
	if (file == NULL)
		return 0;
	ok = fseek(file, offset, SEEK_SET) == 0 &&
		fread(bytes, 1, count, file) == count;
	fclose(file);
	return ok;
}

static int ReadFixturePage(unsigned page_number, unsigned char *page)
{
	return ReadFixtureRange((long)page_number * OPUS_WIN16_FKP_SIZE,
		page, OPUS_WIN16_FKP_SIZE);
}

int main(void)
{
	struct FIB source, decoded;
	struct OpusPcWord3Header pcword3;
	struct OpusPcWord3Chp pcword3_chp;
	struct OpusPcWord3Pap pcword3_pap;
	struct OpusLegacyMathLayout legacy_math;
	unsigned char bytes[OPUS_WIN16_FILE_HEADER_SIZE];
	static const unsigned char readme_chpx_plcbte[28] = {
		0x80,0x01,0x00,0x00, 0x61,0x20,0x00,0x00,
		0x39,0x64,0x00,0x00, 0x59,0x75,0x00,0x00,
		0xb9,0x75,0x00,0x00, 0x3b,0x00,0x3c,0x00,
		0x3d,0x00,0x3e,0x00
	};
	static const unsigned char readme_plcfsed[14] = {
		0x00,0x00,0x00,0x00, 0x36,0x74,0x00,0x00,
		0x10,0x00, 0xb6,0x75,0x00,0x00
	};
	int32_t cps[5];
	int32_t pgd_cps[15];
	int32_t fld_cps[29];
	int32_t bkf_cps[7];
	int32_t bkl_cps[7];
	uint16_t pns[4];
	struct OpusWin16Sed seds[1];
	struct OpusWin16Pgd pgds[14];
	struct OpusWin16Fld flds[28];
	struct OpusWin16Bkf bkfs[6];
	struct OpusWin16SttbfEntry sttbf_entries[1];
	struct OpusWin16SttbfEntry assoc_entries[8];
	struct OpusWin16StshLayout stsh_layout;
	struct OpusWin16Estcp estcps[19];
	struct OpusWin16Dop dop;
	struct OpusWin16Wss wss;
	struct OpusWin16Chp chp;
	struct OpusWin16Phe phe;
	size_t entries;
	unsigned char fkp[OPUS_WIN16_FKP_SIZE];
	int32_t fc_first, fc_limit;
	uint16_t property_offset;
	const unsigned char *property;
	size_t property_size, runs;
	unsigned char plcfpgd[200];
	unsigned char plcffld[172];
	unsigned char plcfhdd[12];
	unsigned char plcfbkf[40];
	unsigned char plcfbkl[28];
	unsigned char sttbfffn[12];
	unsigned char stshf[297];
	unsigned char dop_bytes[OPUS_WIN16_DOP_SIZE];
	unsigned char sttbf_assoc[173];
	unsigned char wss_bytes[OPUS_WIN16_WSS_SIZE];
	const unsigned char *plc_records;
	size_t fixture_size;
	uint32_t pcword3_fc_first, pcword3_fc_limit;

	/* Exact PC Word 3/DOS headers from the Cashmere source corpus.  These
	   files have a contiguous body followed by old 128-byte-page formatting
	   tables; they are not Win16 FIBs and must be admitted only by this
	   narrow detector. */
	if (!ReadPathPrefix(OPUS_FLDTYPES_DOC_PATH, bytes,
			OPUS_PCWORD3_HEADER_SIZE, &fixture_size) ||
		!OpusDecodePcWord3Header(bytes, OPUS_PCWORD3_HEADER_SIZE,
			fixture_size, &pcword3))
		return Fail("fldtypes.doc PC Word 3 header was rejected");
	if (fixture_size != 26624 || pcword3.fc_text != 128 ||
		pcword3.fc_mac != 19776 || pcword3.table_pages[0] != 0x00a3 ||
		pcword3.table_pages[5] != 0x00d0 ||
		strcmp(pcword3.style_name, "FLDTYPES.STY") != 0 ||
		strcmp(pcword3.printer_name, "HPLASMS") != 0)
		return Fail("fldtypes.doc PC Word 3 profile changed");
	if (!ReadPathPrefix(OPUS_SRCHTEST_DOC_PATH, bytes,
			OPUS_PCWORD3_HEADER_SIZE, &fixture_size) ||
		!OpusDecodePcWord3Header(bytes, OPUS_PCWORD3_HEADER_SIZE,
			fixture_size, &pcword3))
		return Fail("srchtest.doc PC Word 3 header was rejected");
	if (fixture_size != 25984 || pcword3.fc_mac != 22280 ||
		pcword3.table_pages[0] != 0x00b9 ||
		pcword3.table_pages[5] != 0x00cb ||
		strcmp(pcword3.style_name, "RP.STY") != 0 ||
		strcmp(pcword3.printer_name, "HPLASMS") != 0)
		return Fail("srchtest.doc PC Word 3 profile changed");
	if (OpusDecodePcWord3Header(bytes, OPUS_PCWORD3_HEADER_SIZE - 1,
			fixture_size, &pcword3))
		return Fail("short PC Word 3 header was accepted");
	bytes[0] = 0x9b;
	if (OpusDecodePcWord3Header(bytes, OPUS_PCWORD3_HEADER_SIZE,
			fixture_size, &pcword3))
		return Fail("wrong PC Word 3 magic was accepted");
	if (!ReadPathPrefix(OPUS_SRCHTEST_DOC_PATH, bytes,
			OPUS_PCWORD3_HEADER_SIZE, &fixture_size))
		return Fail("could not restore srchtest.doc header");
	bytes[18] = 0xff; bytes[19] = 0xff;
	if (OpusDecodePcWord3Header(bytes, OPUS_PCWORD3_HEADER_SIZE,
			fixture_size, &pcword3))
		return Fail("out-of-file PC Word 3 table page was accepted");

	/* fldtypes page 155 begins the character table.  Its second run is the
	   italic 10-point running-header title. */
	if (!ReadPathRange(OPUS_FLDTYPES_DOC_PATH, 155L * 128L, bytes, 128) ||
		!OpusDecodePcWord3FodRun(bytes, 128, 1, &pcword3_fc_first,
			&pcword3_fc_limit, &property_offset, &runs) ||
		pcword3_fc_first != 131 || pcword3_fc_limit != 151 || runs != 14 ||
		!OpusGetPcWord3FodProperty(bytes, 128, 1, &property,
			&property_size) || property_size != 3 ||
		memcmp(property, "\x00\x42\x14", 3) != 0 ||
		!OpusDecodePcWord3Chp(property, property_size, &pcword3_chp) ||
		pcword3_chp.f_bold || !pcword3_chp.f_italic ||
		pcword3_chp.f_underline || pcword3_chp.hps != 20)
		return Fail("fldtypes.doc character FOD decoded incorrectly");
	/* Its first paragraph page preserves the one-inch left indent on the
	   omitted running-header paragraph. */
	if (!ReadPathRange(OPUS_FLDTYPES_DOC_PATH, 163L * 128L, bytes, 128) ||
		!OpusGetPcWord3FodProperty(bytes, 128, 0, &property,
			&property_size) ||
		!OpusDecodePcWord3Pap(property, property_size, &pcword3_pap) ||
		pcword3_pap.jc != 0 || pcword3_pap.dxa_left != 1440 ||
		pcword3_pap.dxa_right != 0 || pcword3_pap.dxa_left_first != 0)
		return Fail("fldtypes.doc paragraph FOD decoded incorrectly");
	bytes[127] = 21;
	if (OpusDecodePcWord3FodRun(bytes, 128, 0, &pcword3_fc_first,
			&pcword3_fc_limit, &property_offset, &runs))
		return Fail("oversized PC Word 3 FOD page was accepted");

	if (!ReadPathPrefix(OPUS_MATHDEMO_DOC_PATH, bytes, 259, &fixture_size) ||
		!OpusDecodeLegacyMathLayout(bytes, 259, fixture_size, &legacy_math))
		return Fail("legacy nFib=0 math-demo header was rejected");
	if (fixture_size != 1664 || legacy_math.fc_text != 256 ||
		legacy_math.fc_text_limit != 1051 || legacy_math.ccp_text != 795)
		return Fail("legacy math-demo text extent decoded incorrectly");
	bytes[148] ^= 1;
	if (OpusDecodeLegacyMathLayout(bytes, 259, fixture_size, &legacy_math))
		return Fail("inconsistent legacy math-demo extent was accepted");
	bytes[148] ^= 1;
	if (OpusDecodeLegacyMathLayout(bytes, 258, fixture_size, &legacy_math) ||
		OpusDecodeLegacyMathLayout(bytes, 259, 1050, &legacy_math))
		return Fail("truncated legacy math-demo file was accepted");

	memset(&source, 0, sizeof(source));
	memset(bytes, 0xa5, sizeof(bytes));
	source.wIdent = wMagic;
	source.nFib = nFibCurrent;
	source.nProduct = 0x1234;
	source.nLocale = 0x0409;
	source.pnNext = 7;
	source.fDot = 1;
	source.fComplex = 1;
	source.fHasPic = 1;
	source.cQuickSaves = 9;
	source.nFibBack = nFibBackCurrent;
	source.fcMin = 0x300;
	source.fcMac = 0x12345678;
	source.cbMac = 0x23456789;
	source.ccpText = 0x10203040;
	source.fcStshfOrig = 0x11223344;
	source.cbStshfOrig = 0x5566;
	source.fcClx = 0x34567890;
	source.cbClx = 0x789a;
	source.wSpare4 = -2;
	source.pnChpFirst = 0xabcd;
	source.pnPapFirst = 0xbcde;
	source.cpnBteChp = 0xcdef;
	source.cpnBtePap = 0xdef0;

	if (!OpusEncodeWin16Fib(&source, bytes, sizeof(bytes)))
		return Fail("encode rejected valid FIB");
	if (U16(bytes + 0) != wMagic || U16(bytes + 2) != nFibCurrent ||
		U16(bytes + 10) != 0x009d)
		return Fail("fixed header or flags are not Win16 little-endian");
	if (U32(bytes + 24) != 0x300 || U32(bytes + 28) != 0x12345678 ||
		U32(bytes + 52) != 0x10203040)
		return Fail("FC/CP offsets do not match the historical layout");
	if (U32(bytes + 88) != 0x11223344 || U16(bytes + 92) != 0x5566)
		return Fail("FC/CB pair packing is incorrect");
	if (U16(bytes + 304) != 0xfffe || U16(bytes + 306) != 0xabcd ||
		U16(bytes + 308) != 0xbcde || U16(bytes + 310) != 0xcdef ||
		U16(bytes + 312) != 0xdef0)
		return Fail("Win16 FIB tail offsets are incorrect");
	if (!OpusLooksLikeWin16Fib(bytes, sizeof(bytes)))
		return Fail("wire signature was not recognized");
	if (!OpusDecodeWin16Fib(bytes, sizeof(bytes), &decoded))
		return Fail("decode rejected encoded FIB");
	if (decoded.wIdent != source.wIdent || decoded.nFib != source.nFib ||
		decoded.fcMin != source.fcMin || decoded.fcMac != source.fcMac ||
		decoded.ccpText != source.ccpText ||
		decoded.fcStshfOrig != source.fcStshfOrig ||
		decoded.cbStshfOrig != source.cbStshfOrig ||
		decoded.fcClx != source.fcClx || decoded.cbClx != source.cbClx ||
		decoded.wSpare4 != source.wSpare4 ||
		decoded.pnChpFirst != source.pnChpFirst ||
		decoded.cpnBtePap != source.cpnBtePap)
		return Fail("round-trip changed FIB fields");
	if (OpusDecodeWin16Fib(bytes, OPUS_WIN16_FIB_SIZE - 1, &decoded))
		return Fail("short record was accepted");

	/* Exact bytes at README.DOC's fcPlcfbteChpx.  A native read interprets
	   CP as 8 bytes and PN as 4, yielding one entry instead of four. */
	if (!OpusDecodeWin16Plcbte(readme_chpx_plcbte,
			sizeof(readme_chpx_plcbte), cps, 5, pns, 4, &entries))
		return Fail("README.DOC PLCBTE fixture was rejected");
	if (entries != 4 || cps[0] != 384 || cps[1] != 8289 ||
		cps[2] != 25657 || cps[3] != 30041 || cps[4] != 30137 ||
		pns[0] != 59 || pns[1] != 60 || pns[2] != 61 || pns[3] != 62)
		return Fail("README.DOC PLCBTE decoded incorrectly");
	if (OpusDecodeWin16Plcbte(readme_chpx_plcbte,
			sizeof(readme_chpx_plcbte) - 1, cps, 5, pns, 4, &entries) ||
		OpusDecodeWin16Plcbte(readme_chpx_plcbte,
			sizeof(readme_chpx_plcbte), cps, 4, pns, 4, &entries))
		return Fail("malformed or undersized PLCBTE destination was accepted");

	/* Exact bytes at README.DOC's fcPlcfsed (36137, cb 14). */
	if (!OpusDecodeWin16Plcfsed(readme_plcfsed, sizeof(readme_plcfsed),
			cps, 2, seds, 1, &entries))
		return Fail("README.DOC Plcfsed fixture was rejected");
	if (entries != 1 || cps[0] != 0 || cps[1] != 29750 ||
		seds[0].flags_and_fn != 0x0010 || seds[0].f_spare != 0 ||
		seds[0].f_unk != 0 || seds[0].fn != 4 ||
		seds[0].fc_sepx != 30134)
		return Fail("README.DOC Plcfsed decoded incorrectly");
	if (OpusDecodeWin16Plcfsed(readme_plcfsed,
			sizeof(readme_plcfsed) - 1, cps, 2, seds, 1, &entries) ||
		OpusDecodeWin16Plcfsed(readme_plcfsed,
			sizeof(readme_plcfsed), cps, 1, seds, 1, &entries) ||
		OpusDecodeWin16Plcfsed(readme_plcfsed,
			sizeof(readme_plcfsed), cps, 2, seds, 0, &entries))
		return Fail("malformed or undersized Plcfsed destination was accepted");
	memcpy(bytes, readme_plcfsed, sizeof(readme_plcfsed));
	bytes[4] = bytes[5] = bytes[6] = bytes[7] = 0xff;
	if (OpusDecodeWin16Plcfsed(bytes, sizeof(readme_plcfsed),
			cps, 2, seds, 1, &entries))
		return Fail("descending Plcfsed CP boundaries were accepted");

	/* Exact README.DOC Plcfpgd at fc=36151, cb=200. */
	if (!ReadFixtureRange(36151, plcfpgd, sizeof(plcfpgd)) ||
		!OpusDecodeWin16Plcfpgd(plcfpgd, sizeof(plcfpgd), pgd_cps, 15,
			pgds, 14, &entries))
		return Fail("README.DOC Plcfpgd fixture was rejected");
	if (entries != 14 || pgd_cps[0] != 0 || pgd_cps[1] != 904 ||
		pgd_cps[13] != 28324 || pgd_cps[14] != 29750)
		return Fail("README.DOC Plcfpgd CP boundaries decoded incorrectly");
	if (pgds[0].flags != 0x0208 || pgds[0].f_right != 1 ||
		pgds[0].f_unk != 0 || pgds[0].f_ghost != 0 ||
		pgds[0].bkc != 2 || pgds[0].lnn != 0xffff ||
		pgds[0].cl != 0 || pgds[0].pgn != 1 ||
		pgds[0].dcp_depend != 32)
		return Fail("README.DOC first PGD decoded incorrectly");
	if (pgds[13].flags != 0x0202 || pgds[13].f_right != 0 ||
		pgds[13].f_unk != 1 || pgds[13].bkc != 2 ||
		pgds[13].pgn != 14 || pgds[13].dcp_depend != 0)
		return Fail("README.DOC final PGD decoded incorrectly");
	if (OpusDecodeWin16Plcfpgd(plcfpgd, sizeof(plcfpgd) - 1,
			pgd_cps, 15, pgds, 14, &entries) ||
		OpusDecodeWin16Plcfpgd(plcfpgd, sizeof(plcfpgd),
			pgd_cps, 14, pgds, 14, &entries) ||
		OpusDecodeWin16Plcfpgd(plcfpgd, sizeof(plcfpgd),
			pgd_cps, 15, pgds, 13, &entries))
		return Fail("malformed or undersized Plcfpgd destination was accepted");
	memcpy(bytes, plcfpgd, sizeof(plcfpgd));
	bytes[4] = bytes[5] = bytes[6] = bytes[7] = 0xff;
	if (OpusDecodeWin16Plcfpgd(bytes, sizeof(plcfpgd),
			pgd_cps, 15, pgds, 14, &entries))
		return Fail("descending Plcfpgd CP boundaries were accepted");

	/* Exact README.DOC PlcffldMom at fc=36449, cb=172. */
	if (!ReadFixtureRange(36449, plcffld, sizeof(plcffld)) ||
		!OpusDecodeWin16Plcffld(plcffld, sizeof(plcffld), fld_cps, 29,
			flds, 28, &entries))
		return Fail("README.DOC PlcffldMom fixture was rejected");
	if (entries != 28 || fld_cps[0] != 543 || fld_cps[1] != 564 ||
		fld_cps[27] != 5468 || fld_cps[28] != 29750)
		return Fail("README.DOC PlcffldMom CP boundaries decoded incorrectly");
	if (flds[0].raw_character != 0x13 || flds[0].ch != 19 ||
		flds[0].f_dirty != 0 || flds[0].data != 0x32 ||
		flds[0].f_result_dirty != 0 || flds[0].f_locked != 1 ||
		flds[0].f_private_result != 1 || flds[0].f_nested != 0)
		return Fail("README.DOC begin FLD decoded incorrectly");
	if (flds[27].ch != 21 || flds[27].data != 0x04 ||
		flds[27].f_differ != 0 || flds[27].f_result_dirty != 1 ||
		flds[27].f_result_edited != 0 || flds[27].f_locked != 0)
		return Fail("README.DOC end FLD decoded incorrectly");
	if (OpusDecodeWin16Plcffld(plcffld, sizeof(plcffld) - 1,
			fld_cps, 29, flds, 28, &entries) ||
		OpusDecodeWin16Plcffld(plcffld, sizeof(plcffld),
			fld_cps, 28, flds, 28, &entries) ||
		OpusDecodeWin16Plcffld(plcffld, sizeof(plcffld),
			fld_cps, 29, flds, 27, &entries))
		return Fail("malformed or undersized Plcffld destination was accepted");
	memcpy(bytes, plcffld, sizeof(plcffld));
	bytes[4] = bytes[5] = bytes[6] = bytes[7] = 0;
	if (OpusDecodeWin16Plcffld(bytes, sizeof(plcffld),
			fld_cps, 29, flds, 28, &entries))
		return Fail("descending Plcffld CP boundaries were accepted");

	/* Empty-foo PLCs use the same generic CP32 shape with record_size zero. */
	if (!ReadFixtureRange(36351, plcfhdd, sizeof(plcfhdd)) ||
		!OpusDecodeWin16PlcHeader(plcfhdd, sizeof(plcfhdd), 0,
			cps, 3, &plc_records, &entries) || entries != 2 ||
		cps[0] != 0 || cps[1] != 39 || cps[2] != 45 ||
		plc_records != plcfhdd + sizeof(plcfhdd))
		return Fail("README.DOC CP-only Plcfhdd decoded incorrectly");

	/* Exact README.DOC bookmark PLCs.  Win16 `int` makes each BKF wire
	   record two bytes even though the native host's struct BKF is wider. */
	if (!ReadFixtureRange(36698, plcfbkf, sizeof(plcfbkf)) ||
		!OpusDecodeWin16Plcfbkf(plcfbkf, sizeof(plcfbkf), bkf_cps, 7,
			bkfs, 6, &entries))
		return Fail("README.DOC Plcfbkf fixture was rejected");
	if (entries != 6 || bkf_cps[0] != 904 || bkf_cps[1] != 8626 ||
		bkf_cps[5] != 21155 || bkf_cps[6] != 29711 ||
		bkfs[0].ibkl != 0 || bkfs[1].ibkl != 1 || bkfs[5].ibkl != 5)
		return Fail("README.DOC Plcfbkf decoded incorrectly");
	if (OpusDecodeWin16Plcfbkf(plcfbkf, sizeof(plcfbkf) - 1,
			bkf_cps, 7, bkfs, 6, &entries) ||
		OpusDecodeWin16Plcfbkf(plcfbkf, sizeof(plcfbkf),
			bkf_cps, 6, bkfs, 6, &entries) ||
		OpusDecodeWin16Plcfbkf(plcfbkf, sizeof(plcfbkf),
			bkf_cps, 7, bkfs, 5, &entries))
		return Fail("malformed or undersized Plcfbkf destination was accepted");
	memcpy(bytes, plcfbkf, sizeof(plcfbkf));
	bytes[4] = bytes[5] = bytes[6] = bytes[7] = 0;
	if (OpusDecodeWin16Plcfbkf(bytes, sizeof(plcfbkf),
			bkf_cps, 7, bkfs, 6, &entries))
		return Fail("descending Plcfbkf CP boundaries were accepted");

	if (!ReadFixtureRange(36738, plcfbkl, sizeof(plcfbkl)) ||
		!OpusDecodeWin16PlcHeader(plcfbkl, sizeof(plcfbkl), 0,
			bkl_cps, 7, &plc_records, &entries) || entries != 6 ||
		bkl_cps[0] != 936 || bkl_cps[1] != 8663 ||
		bkl_cps[5] != 21190 || bkl_cps[6] != 29711 ||
		plc_records != plcfbkl + sizeof(plcfbkl))
		return Fail("README.DOC CP-only Plcfbkl decoded incorrectly");
	if (OpusDecodeWin16PlcHeader(plcfbkl, sizeof(plcfbkl) - 1, 0,
			bkl_cps, 7, &plc_records, &entries) ||
		OpusDecodeWin16PlcHeader(plcfbkl, sizeof(plcfbkl), 0,
			bkl_cps, 6, &plc_records, &entries))
		return Fail("malformed or undersized Plcfbkl destination was accepted");
	memcpy(bytes, plcfbkl, sizeof(plcfbkl));
	bytes[4] = bytes[5] = bytes[6] = bytes[7] = 0;
	if (OpusDecodeWin16PlcHeader(bytes, sizeof(plcfbkl), 0,
			bkl_cps, 7, &plc_records, &entries))
		return Fail("descending Plcfbkl CP boundaries were accepted");

	/* Synthetic command tables. README has cbCmds == 0. */
	{
		unsigned char mtm_wire[10] = {
			2,0, 0x53,0xe1, 0xfe,0xff, 0x06,0x40, 0x11,0
		};
		unsigned char kme_wire[10] = {
			2,0, 0x34,0x62, 0xff,0xff, 0x41,0x10, 0x05,0
		};
		struct OpusWin16Mtm mtms[2];
		struct OpusWin16Kme kmes[2];
		size_t count;
		if (!OpusDecodeWin16MtmTable(mtm_wire, sizeof(mtm_wire),
				mtms, 2, &count) || count != 2 || mtms[0].imnu != 3 ||
			mtms[0].ibst != 0x15 || !mtms[0].f_spare ||
			!mtms[0].f_undo || !mtms[0].f_remove ||
			mtms[0].reference != -2 || mtms[1].imnu != 6 ||
			mtms[1].reference != 17)
			return Fail("synthetic Win16 MTM table decoded incorrectly");
		if (!OpusDecodeWin16KmeTable(kme_wire, sizeof(kme_wire),
				kmes, 2, &count) || count != 2 || kmes[0].kc != 0x234 ||
			kmes[0].kt != 6 || kmes[0].reference != -1 ||
			kmes[1].kc != 0x41 || kmes[1].kt != 1 ||
			kmes[1].reference != 5)
			return Fail("synthetic Win16 KME table decoded incorrectly");
		if (OpusDecodeWin16MtmTable(mtm_wire, sizeof(mtm_wire) - 1,
				mtms, 2, &count) ||
			OpusDecodeWin16MtmTable(mtm_wire, sizeof(mtm_wire),
				mtms, 1, &count) ||
			OpusDecodeWin16KmeTable(kme_wire, sizeof(kme_wire) - 1,
				kmes, 2, &count) ||
			OpusDecodeWin16KmeTable(kme_wire, sizeof(kme_wire),
				NULL, 2, &count))
			return Fail("malformed or undersized command table was accepted");
		mtm_wire[0] = 3;
		kme_wire[0] = 3;
		if (OpusDecodeWin16MtmTable(mtm_wire, sizeof(mtm_wire),
				mtms, 2, &count) ||
			OpusDecodeWin16KmeTable(kme_wire, sizeof(kme_wire),
				kmes, 2, &count))
			return Fail("command table with mismatched count was accepted");
	}

	/* Synthetic CLX: one PRC followed by the required terminal Plcpcd. README
	   is non-complex and contains no CLX payload, so do not attribute this
	   fixture to it. */
	{
		unsigned char clx[36] = {
			1, 2, 0, 0xaa, 0xbb,
			2, 28, 0,
			0,0,0,0, 5,0,0,0, 9,0,0,0,
			3,7, 100,0,0,0, 1,0,
			0,8, 200,0,0,0, 2,4
		};
		struct OpusWin16ClxPrc prcs[1];
		struct OpusWin16Pcd pcds[2];
		int32_t clx_cps[3];
		size_t cprc, cpcd;
		if (!OpusDecodeWin16Clx(clx, sizeof(clx), prcs, 1,
				clx_cps, 3, pcds, 2, &cprc, &cpcd) ||
			cprc != 1 || cpcd != 2 || prcs[0].payload_offset != 3 ||
			prcs[0].payload_size != 2 || clx_cps[0] != 0 ||
			clx_cps[1] != 5 || clx_cps[2] != 9 ||
			!pcds[0].f_no_para_last || !pcds[0].f_paph_nil ||
			pcds[0].fn != 7 || pcds[0].fc != 100 || pcds[0].prm != 1 ||
			pcds[1].fn != 8 || pcds[1].fc != 200 || pcds[1].prm != 0x402)
			return Fail("synthetic CLX/PCD decoded incorrectly");
		if (OpusDecodeWin16Clx(NULL, 0, prcs, 1, clx_cps, 3,
				pcds, 2, &cprc, &cpcd) ||
			OpusDecodeWin16Clx(clx, sizeof(clx) - 1, prcs, 1,
				clx_cps, 3, pcds, 2, &cprc, &cpcd) ||
			OpusDecodeWin16Clx(clx, sizeof(clx), prcs, 0,
				clx_cps, 3, pcds, 2, &cprc, &cpcd) ||
			OpusDecodeWin16Clx(clx, sizeof(clx), prcs, 1,
				clx_cps, 2, pcds, 2, &cprc, &cpcd))
			return Fail("truncated or undersized CLX was accepted");
		memcpy(bytes, clx, sizeof(clx));
		bytes[5] = 1; /* PRC after the first PRC, without a terminal Plcpcd. */
		if (OpusDecodeWin16Clx(bytes, sizeof(clx), prcs, 1,
				clx_cps, 3, pcds, 2, &cprc, &cpcd))
			return Fail("CLX without terminal Plcpcd was accepted");
		memcpy(bytes, clx, sizeof(clx));
		bytes[16] = 4; /* third CP descends from five to four. */
		if (OpusDecodeWin16Clx(bytes, sizeof(clx), prcs, 1,
				clx_cps, 3, pcds, 2, &cprc, &cpcd))
			return Fail("CLX with descending CPs was accepted");
		memcpy(bytes, clx, sizeof(clx));
		bytes[26] = 3; /* complex PRM references nonexistent PRC index one. */
		if (OpusDecodeWin16Clx(bytes, sizeof(clx), prcs, 1,
				clx_cps, 3, pcds, 2, &cprc, &cpcd))
			return Fail("CLX with out-of-range PRC index was accepted");
	}

	/* In DocReadFnPpnFib order, the glossary tables after bookmarks are empty;
	   README's next populated structure is Sttbfffn at fc=36437, cb=12. */
	if (!ReadFixtureRange(0, bytes, OPUS_WIN16_FIB_SIZE) ||
		!OpusDecodeWin16Fib(bytes, OPUS_WIN16_FIB_SIZE, &decoded) ||
		decoded.cbSttbfglsy != 0 || decoded.cbPlcfglsy != 0 ||
		decoded.fcSttbfffn != 36437 || decoded.cbSttbfffn != 12)
		return Fail("README.DOC FIB does not identify Sttbfffn as expected");
	if (!ReadFixtureRange(decoded.fcSttbfffn, sttbfffn, sizeof(sttbfffn)) ||
		!OpusDecodeWin16Sttbf(sttbfffn, sizeof(sttbfffn),
			sttbf_entries, 1, &entries))
		return Fail("README.DOC Sttbfffn fixture was rejected");
	if (entries != 1 || sttbf_entries[0].offset != 3 ||
		sttbf_entries[0].byte_count != 9 ||
		memcmp(sttbfffn + sttbf_entries[0].offset,
			"\0TmsRmn\0\0", 9) != 0)
		return Fail("README.DOC Sttbfffn decoded incorrectly");
	if (OpusDecodeWin16Sttbf(sttbfffn, sizeof(sttbfffn) - 1,
			sttbf_entries, 1, &entries) ||
		OpusDecodeWin16Sttbf(sttbfffn, sizeof(sttbfffn),
			sttbf_entries, 0, &entries))
		return Fail("malformed or undersized Sttbfffn destination was accepted");
	memcpy(bytes, sttbfffn, sizeof(sttbfffn));
	bytes[2] = 10;
	if (OpusDecodeWin16Sttbf(bytes, sizeof(sttbfffn),
			sttbf_entries, 1, &entries))
		return Fail("truncated Sttbfffn record was accepted");
	memcpy(bytes, sttbfffn, sizeof(sttbfffn));
	bytes[0] = 11;
	if (OpusDecodeWin16Sttbf(bytes, sizeof(sttbfffn),
			sttbf_entries, 1, &entries))
		return Fail("mismatched Sttbfffn byte count was accepted");

	/* README's style sheet is a variable-width compound block, but its final
	   array is a fixed two-byte ESTCP PL.  Decode only that bounded checkpoint
	   while preserving offsets to the three preceding style-rule STTBFs. */
	if (decoded.fcStshf != 35840 || decoded.cbStshf != sizeof(stshf) ||
		!ReadFixtureRange(decoded.fcStshf, stshf, sizeof(stshf)) ||
		!OpusDecodeWin16StshEstcp(stshf, sizeof(stshf), &stsh_layout,
			estcps, 19))
		return Fail("README.DOC STSH/ESTCP fixture was rejected");
	if (stsh_layout.cstc_std != 14 || stsh_layout.name_offset != 2 ||
		stsh_layout.name_size != 39 || stsh_layout.chpx_offset != 41 ||
		stsh_layout.chpx_size != 54 || stsh_layout.papx_offset != 95 ||
		stsh_layout.papx_size != 162 || stsh_layout.estcp_offset != 259 ||
		stsh_layout.estcp_count != 19)
		return Fail("README.DOC STSH compound offsets decoded incorrectly");
	if (estcps[0].stc_next != 0xf2 || estcps[0].stc_base != 0 ||
		estcps[1].stc_next != 0xf3 || estcps[3].stc_next != 0xf5 ||
		estcps[4].stc_next != 0xff || estcps[14].stc_base != 0xde ||
		estcps[18].stc_next != 4 || estcps[18].stc_base != 0xfa)
		return Fail("README.DOC ESTCP records decoded incorrectly");
	if (OpusDecodeWin16StshEstcp(stshf, sizeof(stshf) - 1,
			&stsh_layout, estcps, 19) ||
		OpusDecodeWin16StshEstcp(stshf, sizeof(stshf),
			&stsh_layout, estcps, 18) ||
		OpusDecodeWin16StshEstcp(stshf, sizeof(stshf), NULL, estcps, 19) ||
		!OpusDecodeWin16StshEstcp(stshf, sizeof(stshf),
			&stsh_layout, NULL, 0) ||
		OpusDecodeWin16StshEstcp(stshf, sizeof(stshf),
			&stsh_layout, NULL, 19))
		return Fail("short or undersized STSH/ESTCP was accepted");
	memcpy(bytes, stshf, sizeof(stshf));
	bytes[2] = 1;
	bytes[3] = 0;
	if (OpusDecodeWin16StshEstcp(bytes, sizeof(stshf),
			&stsh_layout, estcps, 19))
		return Fail("invalid style STTBF extent was accepted");
	memcpy(bytes, stshf, sizeof(stshf));
	bytes[257] = 20;
	if (OpusDecodeWin16StshEstcp(bytes, sizeof(stshf),
			&stsh_layout, estcps, 19))
		return Fail("mismatched ESTCP count was accepted");
	memcpy(bytes, stshf, sizeof(stshf));
	bytes[41 + 2] = 0xfe;
	if (OpusDecodeWin16StshEstcp(bytes, sizeof(stshf),
			&stsh_layout, estcps, 19))
		return Fail("truncated style STTBF record was accepted");

	/* README has no print environment.  The next populated fixed-width
	   structure consumed by DocReadFnPpnFib is DOP (fc=36796, cb=66). */
	if (decoded.fcDop != 36796 || decoded.cbDop != OPUS_WIN16_DOP_SIZE ||
		decoded.cbPrEnv != 0 ||
		!ReadFixtureRange(decoded.fcDop, dop_bytes, sizeof(dop_bytes)) ||
		!OpusDecodeWin16Dop(dop_bytes, sizeof(dop_bytes), &dop))
		return Fail("README.DOC DOP fixture was rejected");
	if (dop.view_flags != 0x0022 || dop.f_facing_pages != 0 ||
		dop.f_widow_control != 1 || dop.fpc != 1 || dop.f_wide != 0 ||
		dop.grpf_ihdt != 0 || dop.footnote_flags != 2 ||
		dop.f_ftn_restart != 0 || dop.n_ftn != 1 ||
		dop.revision_flags != 0x0303 || dop.irm_bar != 3 ||
		dop.irm_props != 3 || dop.f_rev_marking != 0 ||
		dop.option_flags != 0x000e || dop.f_backup != 0 ||
		dop.f_exact_c_words != 1 || dop.f_pag_hidden != 1 ||
		dop.f_pag_results != 1 || dop.f_lock_atn != 0 ||
		dop.f_mirror_margins != 0)
		return Fail("README.DOC DOP packed flags decoded incorrectly");
	if (dop.ya_page != 15840 || dop.xa_page != 12240 ||
		dop.dya_top != 1440 || dop.dxa_left != 1800 ||
		dop.dya_bottom != 1440 || dop.dxa_right != 1800 ||
		dop.dxa_gutter != 0 || dop.dxa_tab != 720 || dop.dxa_hot_z != 360 ||
		dop.dttm_created != 0xa5a6eb00u ||
		dop.dttm_revised != 0xa5a6eb00u || dop.dttm_last_print != 0 ||
		dop.n_revision != 2 || dop.tm_edited != 0 || dop.c_words != 4350 ||
		dop.c_ch != 29705 || dop.c_pg != 14)
		return Fail("README.DOC DOP measurements or summary decoded incorrectly");
	if (OpusDecodeWin16Dop(dop_bytes, sizeof(dop_bytes) - 1, &dop) ||
		OpusDecodeWin16Dop(dop_bytes, sizeof(dop_bytes) + 1, &dop) ||
		OpusDecodeWin16Dop(dop_bytes, sizeof(dop_bytes), NULL))
		return Fail("malformed DOP size or destination was accepted");

	/* The next populated DocReadFnPpnFib structure is the associated-string
	   STTBF.  Its first two entries are empty, which is important on LP64:
	   the native reader currently consumes sizeof(int)==4 for the two-byte
	   wire extent and would silently eat both empty slots. */
	if (decoded.fcSttbfAssoc != 36862 ||
		decoded.cbSttbfAssoc != sizeof(sttbf_assoc) ||
		!ReadFixtureRange(decoded.fcSttbfAssoc, sttbf_assoc,
			sizeof(sttbf_assoc)) ||
		!OpusDecodeWin16Sttbf(sttbf_assoc, sizeof(sttbf_assoc),
			assoc_entries, 8, &entries))
		return Fail("README.DOC SttbfAssoc fixture was rejected");
	if (entries != 8 || assoc_entries[0].offset != 3 ||
		assoc_entries[0].byte_count != 0 ||
		assoc_entries[1].offset != 4 || assoc_entries[1].byte_count != 0 ||
		assoc_entries[2].offset != 5 || assoc_entries[2].byte_count != 55 ||
		assoc_entries[3].offset != 61 || assoc_entries[3].byte_count != 58 ||
		assoc_entries[4].offset != 120 || assoc_entries[4].byte_count != 32 ||
		assoc_entries[5].offset != 153 || assoc_entries[5].byte_count != 0 ||
		assoc_entries[6].offset != 154 || assoc_entries[6].byte_count != 9 ||
		assoc_entries[7].offset != 164 || assoc_entries[7].byte_count != 9 ||
		memcmp(sttbf_assoc + assoc_entries[2].offset,
			"Additional Information About Microsoft Word for Windows", 55) ||
		memcmp(sttbf_assoc + assoc_entries[6].offset, "Microsoft", 9))
		return Fail("README.DOC SttbfAssoc slots decoded incorrectly");
	if (OpusDecodeWin16Sttbf(sttbf_assoc, sizeof(sttbf_assoc),
			assoc_entries, 7, &entries))
		return Fail("undersized SttbfAssoc destination was accepted");
	if (!OpusDecodeWin16Sttbf(sttbf_assoc, sizeof(sttbf_assoc),
			NULL, 0, &entries) || entries != 8 ||
		OpusDecodeWin16Sttbf(sttbf_assoc, sizeof(sttbf_assoc),
			NULL, 1, &entries))
		return Fail("SttbfAssoc validation/count query failed");
	memcpy(bytes, sttbf_assoc, sizeof(sttbf_assoc));
	bytes[163] = 10;
	if (OpusDecodeWin16Sttbf(bytes, sizeof(sttbf_assoc),
			assoc_entries, 8, &entries))
		return Fail("truncated SttbfAssoc final slot was accepted");

	/* After subdocument construction DocReadFnPpnFib restores this optional
	   window selection state. README's record is the exact 30-byte Win16
	   SELS layout; native CP widening makes a direct struct read unsafe. */
	if (decoded.fcWss != 36766 || decoded.cbWss != OPUS_WIN16_WSS_SIZE ||
		!ReadFixtureRange(decoded.fcWss, wss_bytes, sizeof(wss_bytes)) ||
		!OpusDecodeWin16Wss(wss_bytes, sizeof(wss_bytes), &wss))
		return Fail("README.DOC WSS fixture was rejected");
	if (wss.selection_flags != 0x8000 || wss.f_forward != 1 ||
		wss.f_ins_end != 0 || wss.cp_first != 0 || wss.cp_limit != 0 ||
		wss.doc != 8 || wss.xp_first != -32768 || wss.xp_limit != 0 ||
		wss.cp_anchor != 0 || wss.sty != 0 ||
		wss.itc_opposite_anchor != 0 || wss.cp_anchor_shrink != 0)
		return Fail("README.DOC WSS selection state decoded incorrectly");
	if (OpusDecodeWin16Wss(wss_bytes, sizeof(wss_bytes) - 1, &wss) ||
		OpusDecodeWin16Wss(wss_bytes, sizeof(wss_bytes) + 1, &wss) ||
		OpusDecodeWin16Wss(wss_bytes, sizeof(wss_bytes), NULL))
		return Fail("malformed WSS size or destination was accepted");

	/* Exact CHPX page selected by the first README PLCBTE entry. */
	if (!ReadFixturePage(59, fkp))
		return Fail("could not read README.DOC CHPX FKP fixture");
	if (!OpusDecodeWin16FkpRun(fkp, sizeof(fkp), 1, &fc_first,
			&fc_limit, &property_offset, &runs) ||
		runs != 98 || fc_first != 470 || fc_limit != 514 ||
		property_offset != 508)
		return Fail("README.DOC CHPX FKP run decoded incorrectly");
	if (!OpusGetWin16FkpProperty(fkp, sizeof(fkp), 1, 0,
			&property, &property_size) || property_size != 1 ||
			property[0] != 3)
		return Fail("README.DOC CHPX property decoded incorrectly");
	if (!OpusDecodeWin16Chpx(property, property_size, &chp) ||
		!chp.f_bold || !chp.f_italic || chp.f_strike || chp.fs_ftc ||
		chp.ftc != 0 || chp.fc_pic != 0)
		return Fail("README.DOC CHPX semantic fields decoded incorrectly");
	if (!OpusGetWin16FkpProperty(fkp, sizeof(fkp), 0, 0,
			&property, &property_size) || property != NULL || property_size != 0)
		return Fail("default CHPX property was not preserved");

	/* Exact first PAPX page (README's PAP PLCBTE starts at page 63). */
	if (!ReadFixturePage(63, fkp))
		return Fail("could not read README.DOC PAPX FKP fixture");
	if (!OpusDecodeWin16FkpRun(fkp, sizeof(fkp), 0, &fc_first,
			&fc_limit, &property_offset, &runs) ||
		runs != 26 || fc_first != 384 || fc_limit != 441 ||
		property_offset != 502)
		return Fail("README.DOC PAPX FKP run decoded incorrectly");
	if (!OpusGetWin16FkpProperty(fkp, sizeof(fkp), 0, 1,
			&property, &property_size) || property_size != 8 ||
			property[0] != 0xfe || property[7] != 0)
		return Fail("README.DOC PAPX property decoded incorrectly");
	if (!OpusDecodeWin16Phe(property + 1, OPUS_WIN16_PHE_SIZE, &phe) ||
		phe.f_unk || phe.f_diff_lines || phe.cl_mac != 1 ||
		phe.dxa_col != 8640 || phe.dyl_line != 278)
		return Fail("README.DOC PAPX PHE decoded incorrectly");
	fkp[502] = 255;
	if (OpusGetWin16FkpProperty(fkp, sizeof(fkp), 0, 1,
			&property, &property_size))
		return Fail("overflowing PAPX property was accepted");
	if (!ReadFixturePage(63, fkp))
		return Fail("could not restore README.DOC PAPX FKP fixture");

	/* Shape and monotonic-boundary checks fail closed. */
	fkp[OPUS_WIN16_FKP_SIZE - 1] = 255;
	if (OpusDecodeWin16FkpRun(fkp, sizeof(fkp), 0, &fc_first,
			&fc_limit, &property_offset, &runs))
		return Fail("impossible FKP run count was accepted");
	if (OpusDecodeWin16FkpRun(fkp, OPUS_WIN16_FKP_SIZE - 1, 0,
			&fc_first, &fc_limit, &property_offset, &runs))
		return Fail("short FKP page was accepted");

	printf("opus_doc_codec_test: PASS (%u-byte Win16 FIB + PLCBTE/FKP/SED/PGD/FLD/BKF/BKL/STTBF/STSH-ESTCP/DOP/ASSOC/WSS)\n",
		(unsigned)OPUS_WIN16_FIB_SIZE);
	return 0;
}
