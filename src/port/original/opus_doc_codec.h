#ifndef OPUS_DOC_CODEC_H
#define OPUS_DOC_CODEC_H

#include <stddef.h>
#include <stdint.h>

struct FIB;

/* Word for Windows stores the FIB as a packed little-endian Win16 record.
 * These helpers keep that representation separate from the native engine
 * structure, whose field widths and padding follow the host ABI. */
#define OPUS_WIN16_FIB_SIZE 314
#define OPUS_WIN16_FILE_HEADER_SIZE 384
#define OPUS_WIN16_FKP_SIZE 512
#define OPUS_WIN16_CHP_SIZE 12
#define OPUS_WIN16_PHE_SIZE 6

/* PC Word 3.x/DOS uses a much older, unrelated 128-byte header.  Its text
 * stream is contiguous from byte 128 to fcMac; the six page numbers identify
 * the formatting tables that follow it.  Keep this detector separate from
 * the Win16 FIB decoder so 0xbe31 can never be mistaken for plain text or a
 * partially supported native FIB. */
#define OPUS_PCWORD3_HEADER_SIZE 128
#define OPUS_PCWORD3_FOD_PAGE_SIZE 128
#define OPUS_PCWORD3_MAGIC 0xbe31

struct OpusPcWord3Header {
	uint32_t fc_text;
	uint32_t fc_mac;
	uint16_t table_pages[6];
	char style_name[33];
	char printer_name[17];
};

int OpusDecodePcWord3Header(const void *bytes, size_t byte_count,
		size_t file_size, struct OpusPcWord3Header *header);

/* Character and paragraph formatting pages contain a four-byte first FC,
 * followed by six-byte FODs (FC limit plus property offset), packed FPROPs,
 * and a one-byte FOD count.  A property offset of 0xffff selects defaults;
 * other offsets are relative to the FOD array at byte four and point at the
 * property count; the payload immediately follows it. */
int OpusDecodePcWord3FodRun(const void *bytes, size_t byte_count,
		size_t run_index, uint32_t *fc_first, uint32_t *fc_limit,
		uint16_t *property_offset, size_t *run_count);
int OpusGetPcWord3FodProperty(const void *bytes, size_t byte_count,
		size_t run_index, const unsigned char **property,
		size_t *property_size);

struct OpusPcWord3Chp {
	uint8_t f_bold, f_italic, f_underline;
	uint8_t hps;
};
int OpusDecodePcWord3Chp(const void *bytes, size_t byte_count,
		struct OpusPcWord3Chp *chp);

struct OpusPcWord3Pap {
	uint8_t jc;
	int16_t dxa_right, dxa_left, dxa_left_first;
};
int OpusDecodePcWord3Pap(const void *bytes, size_t byte_count,
		struct OpusPcWord3Pap *pap);

int OpusDecodeWin16Fib(const void *bytes, size_t byte_count,
		struct FIB *fib);
int OpusEncodeWin16Fib(const struct FIB *fib, void *bytes,
		size_t byte_count);
int OpusLooksLikeWin16Fib(const void *bytes, size_t byte_count);

/* This pre-release Opus document predates numbered FIBs. Its compact header
 * stores fcMac at byte 14 and ccpText at byte 148; text starts at the old
 * two-page (2 * 128 byte) boundary. Keep this separate from Win16 decoding. */
struct OpusLegacyMathLayout {
	uint32_t fc_text;
	uint32_t fc_text_limit;
	uint32_t ccp_text;
};
int OpusDecodeLegacyMathLayout(const void *bytes, size_t byte_count,
		size_t file_size, struct OpusLegacyMathLayout *layout);

/* A PLCBTE wire record is (iMac + 1) packed 32-bit CP boundaries followed
 * by iMac packed 16-bit page numbers.  Decode into fixed-width arrays so the
 * engine can widen them into its native PLC representation deliberately. */
int OpusDecodeWin16Plcbte(const void *bytes, size_t byte_count,
		int32_t *cps, size_t cp_capacity, uint16_t *pns,
		size_t pn_capacity, size_t *entry_count);

/* Read one run from a Win16 512-byte FKP without applying the host's FC64
 * struct overlay. property_offset is the byte address encoded by the FKP's
 * half-byte-address run table (zero means standard/default properties). */
int OpusDecodeWin16FkpRun(const void *bytes, size_t byte_count,
		size_t run_index, int32_t *fc_first, int32_t *fc_limit,
		uint16_t *property_offset, size_t *run_count);

/* Return a validated property payload for a run. PAPX stores its leading
 * size in words; CHPX stores bytes. The returned pointer aliases bytes. */
int OpusGetWin16FkpProperty(const void *bytes, size_t byte_count,
		size_t run_index, int size_is_words,
		const unsigned char **property, size_t *property_size);

/* CHPX is a byte prefix of the packed twelve-byte Win16 CHP. */
struct OpusWin16Chp {
	uint8_t f_bold, f_italic, f_strike, f_outline;
	uint8_t f_fld_vanish, f_small_caps, f_caps, f_vanish;
	uint8_t f_rmark, f_spec;
	uint8_t fs_ico, fs_ftc, fs_hps, fs_kul, fs_pos, fs_space;
	uint16_t ftc;
	uint8_t hps, hps_pos;
	int8_t qps_space;
	uint8_t ico, kul, f_sys_vanish;
	int32_t fc_pic;
};
int OpusDecodeWin16Chpx(const void *bytes, size_t byte_count,
		struct OpusWin16Chp *chp);

/* PHE is the fixed six-byte paragraph-height prefix following PAPX's stc. */
struct OpusWin16Phe {
	uint8_t f_unk, f_diff_lines, cl_mac;
	int16_t dxa_col;
	uint16_t dyl_line;
};
int OpusDecodeWin16Phe(const void *bytes, size_t byte_count,
		struct OpusWin16Phe *phe);

struct OpusWin16Sed {
	uint16_t flags_and_fn;
	uint8_t f_spare;
	uint8_t f_unk;
	uint16_t fn;
	int32_t fc_sepx;
};

/* Plcfsed is a CP32 PLC whose six-byte records are one packed 16-bit
 * flags/fn word followed by FC32. */
int OpusDecodeWin16Plcfsed(const void *bytes, size_t byte_count,
		int32_t *cps, size_t cp_capacity, struct OpusWin16Sed *seds,
		size_t sed_capacity, size_t *entry_count);

struct OpusWin16Pgd {
	uint16_t flags;
	uint8_t f_continue;
	uint8_t f_unk;
	uint8_t f_right;
	uint8_t f_pgn_restart;
	uint8_t f_empty_page;
	uint8_t f_all_ftn;
	uint8_t f_ghost;
	uint8_t bkc;
	uint16_t lnn;
	int16_t cl;
	uint16_t pgn;
	int16_t dcp_depend;
};

/* Plcfpgd is a CP32 PLC with ten-byte, entirely Win16-sized PGD records. */
int OpusDecodeWin16Plcfpgd(const void *bytes, size_t byte_count,
		int32_t *cps, size_t cp_capacity, struct OpusWin16Pgd *pgds,
		size_t pgd_capacity, size_t *entry_count);

/* Validate the common PLC shape and decode its CP32 boundary array. Records
 * aliases the first packed record in bytes. */
int OpusDecodeWin16PlcHeader(const void *bytes, size_t byte_count,
		size_t record_size, int32_t *cps, size_t cp_capacity,
		const unsigned char **records, size_t *entry_count);

struct OpusWin16Fld {
	uint8_t raw_character;
	uint8_t ch;
	uint8_t f_dirty;
	uint8_t data;
	uint8_t f_differ;
	uint8_t f_result_dirty;
	uint8_t f_result_edited;
	uint8_t f_locked;
	uint8_t f_private_result;
	uint8_t f_nested;
};

/* Plcffld is a CP32 PLC with two packed bytes per field marker. */
int OpusDecodeWin16Plcffld(const void *bytes, size_t byte_count,
		int32_t *cps, size_t cp_capacity, struct OpusWin16Fld *flds,
		size_t fld_capacity, size_t *entry_count);

struct OpusWin16Bkf {
	int32_t ibkl;
};

/* Plcfbkf is a CP32 PLC whose records contain one Win16 int16 index into
 * the corresponding CP-only Plcfbkl.  Decode it into an explicit four-byte
 * signed field; the historical two-byte wire record must not be overlaid
 * with the native struct BKF. */
int OpusDecodeWin16Plcfbkf(const void *bytes, size_t byte_count,
		int32_t *cps, size_t cp_capacity, struct OpusWin16Bkf *bkfs,
		size_t bkf_capacity, size_t *entry_count);

struct OpusWin16ClxPrc {
	uint32_t payload_offset;
	uint16_t payload_size;
};

struct OpusWin16Pcd {
	uint8_t flags;
	uint8_t f_no_para_last;
	uint8_t f_paph_nil;
	uint8_t fn;
	int32_t fc;
	uint16_t prm;
};

/* CLX is zero or more ordered PRC records followed by exactly one terminal
 * Plcpcd. A zero-byte CLX is valid only for a non-complex document and is
 * represented by the caller not invoking this decoder. */
int OpusDecodeWin16Clx(const void *bytes, size_t byte_count,
		struct OpusWin16ClxPrc *prcs, size_t prc_capacity,
		int32_t *cps, size_t cp_capacity, struct OpusWin16Pcd *pcds,
		size_t pcd_capacity, size_t *prc_count, size_t *pcd_count);

struct OpusWin16Mtm {
	uint8_t imnu;
	uint16_t ibst;
	uint8_t f_spare;
	uint8_t f_undo;
	uint8_t f_remove;
	int16_t reference;
};

struct OpusWin16Kme {
	uint16_t kc;
	uint8_t kt;
	int16_t reference;
};

/* Command-table arrays begin with a Win16 uint16 count and contain two
 * uint16 words per packed MTM/KME. The caller supplies exactly the bounded
 * table slice, independent of the preceding command-name STTBF. */
int OpusDecodeWin16MtmTable(const void *bytes, size_t byte_count,
		struct OpusWin16Mtm *records, size_t record_capacity,
		size_t *record_count);
int OpusDecodeWin16KmeTable(const void *bytes, size_t byte_count,
		struct OpusWin16Kme *records, size_t record_capacity,
		size_t *record_count);

struct OpusWin16SttbfEntry {
	uint16_t offset;
	uint16_t byte_count;
};

/* A Win16 STTBF begins with a packed 16-bit total byte count followed by
 * byte-counted records.  Entry offsets point at record payloads within bytes;
 * no native STTB header or host pointer is overlaid on the wire data. */
int OpusDecodeWin16Sttbf(const void *bytes, size_t byte_count,
		struct OpusWin16SttbfEntry *entries, size_t entry_capacity,
		size_t *entry_count);

struct OpusWin16Estcp {
	uint8_t stc_next;
	uint8_t stc_base;
};

struct OpusWin16StshLayout {
	uint16_t cstc_std;
	uint32_t name_offset;
	uint16_t name_size;
	uint32_t chpx_offset;
	uint16_t chpx_size;
	uint32_t papx_offset;
	uint16_t papx_size;
	uint32_t estcp_offset;
	uint16_t estcp_count;
};

/* A Win16 style sheet is cstcStd, three variable-width style-rule STTBFs,
 * then a packed PL of two-byte ESTCP records.  This bounded decoder validates
 * the compound offsets and null-entry rules before exposing the fixed tail. */
int OpusDecodeWin16StshEstcp(const void *bytes, size_t byte_count,
		struct OpusWin16StshLayout *layout,
		struct OpusWin16Estcp *estcps, size_t estcp_capacity);

#define OPUS_WIN16_DOP_SIZE 66

/* The document-properties record is a fixed 66-byte Win16 structure.  Keep
 * all packed flag words and 16/32-bit measurements explicit: the native DOP
 * contains Win16 int/long fields and cannot be overlaid on a modern host. */
struct OpusWin16Dop {
	uint16_t view_flags;
	uint8_t f_facing_pages;
	uint8_t f_widow_control;
	uint8_t fpc;
	uint8_t f_wide;
	uint8_t grpf_ihdt;
	uint16_t footnote_flags;
	uint8_t f_ftn_restart;
	uint16_t n_ftn;
	uint16_t revision_flags;
	uint8_t irm_bar;
	uint8_t irm_props;
	uint8_t f_rev_marking;
	uint16_t option_flags;
	uint8_t f_backup;
	uint8_t f_exact_c_words;
	uint8_t f_pag_hidden;
	uint8_t f_pag_results;
	uint8_t f_lock_atn;
	uint8_t f_mirror_margins;
	uint16_t f_spares;
	uint16_t ya_page;
	uint16_t xa_page;
	int16_t dya_top;
	uint16_t dxa_left;
	int16_t dya_bottom;
	uint16_t dxa_right;
	uint16_t dxa_gutter;
	uint16_t dxa_tab;
	uint16_t w_spare;
	uint16_t dxa_hot_z;
	uint16_t rgw_spare[2];
	uint32_t dttm_created;
	uint32_t dttm_revised;
	uint32_t dttm_last_print;
	int16_t n_revision;
	int32_t tm_edited;
	int32_t c_words;
	int32_t c_ch;
	int16_t c_pg;
	uint16_t rgw_spare_doc_sum[2];
};

int OpusDecodeWin16Dop(const void *bytes, size_t byte_count,
		struct OpusWin16Dop *dop);

#define OPUS_WIN16_WSS_SIZE 30

/* Win16 WSS is exactly one 30-byte SELS.  The native SELS cannot be read
 * directly: CP widens on the host and every following offset moves. */
struct OpusWin16Wss {
	uint16_t selection_flags;
	uint8_t f_forward;
	uint8_t f_ins_end;
	int32_t cp_first;
	int32_t cp_limit;
	int16_t doc;
	int16_t xp_first;
	int16_t xp_limit;
	int32_t cp_anchor;
	int16_t sty;
	int16_t itc_opposite_anchor;
	int32_t cp_anchor_shrink;
};

int OpusDecodeWin16Wss(const void *bytes, size_t byte_count,
		struct OpusWin16Wss *wss);

#endif
