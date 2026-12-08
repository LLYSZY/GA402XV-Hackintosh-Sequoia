#ifndef CS35L41_REGS_HPP
#define CS35L41_REGS_HPP

#include <stdint.h>
#include <stddef.h>

// Core Device ID & Control Registers (32-bit Big-Endian over I2C)
#define CS35L41_DEVID                   0x00000000U
#define CS35L41_REVID                   0x00000004U
#define CS35L41_FABID                   0x00000008U
#define CS35L41_RELID                   0x0000000CU
#define CS35L41_OTPID                   0x00000010U
#define CS35L41_SFT_RESET               0x00000020U
#define CS35L41_TEST_KEY_CTL            0x00000040U
#define CS35L41_USER_KEY_CTL            0x00000044U
#define CS35L41_OTP_MEM0                0x00000400U
#define CS35L41_OTP_SIZE_WORDS          32

#define CS35L41_PWR_CTRL1               0x00002014U
#define CS35L41_PWR_CTRL2               0x00002018U
#define CS35L41_PWR_CTRL3               0x0000201CU
#define CS35L41_PROTECT_REL_ERR_IGN     0x00002034U
#define CS35L41_GPIO_PAD_CONTROL        0x0000242CU
#define CS35L41_PLL_CLK_CTRL            0x00002C04U
#define CS35L41_DSP_CLK_CTRL            0x00002C08U
#define CS35L41_GLOBAL_CLK_CTRL         0x00002C0CU
#define CS35L41_TST_FS_MON0             0x00002D10U

#define CS35L41_BSTCVRT_VCTRL1          0x00003800U
#define CS35L41_BSTCVRT_VCTRL2          0x00003804U
#define CS35L41_BSTCVRT_PEAK_CUR        0x00003808U
#define CS35L41_BSTCVRT_COEFF           0x00003810U
#define CS35L41_BSTCVRT_SLOPE_LBST      0x00003814U
#define CS35L41_BSTCVRT_DCM_CTRL        0x0000381CU

#define CS35L41_VIMON_SPKMON_RESYNC     0x00004100U
#define CS35L41_DTEMP_CFG               0x00004224U
#define CS35L41_DTEMP_EN                0x00004308U
#define CS35L41_VPVBST_FS_SEL           0x00004400U

#define CS35L41_SP_ENABLES              0x00004800U
#define CS35L41_SP_RATE_CTRL            0x00004804U
#define CS35L41_SP_FORMAT               0x00004808U
#define CS35L41_SP_HIZ_CTRL             0x0000480CU
#define CS35L41_SP_FRAME_TX_SLOT        0x00004810U
#define CS35L41_SP_FRAME_RX_SLOT        0x00004820U
#define CS35L41_SP_TX_WL                0x00004830U
#define CS35L41_SP_RX_WL                0x00004840U

#define CS35L41_DAC_PCM1_SRC            0x00004C00U
#define CS35L41_ASP_TX1_SRC             0x00004C20U
#define CS35L41_ASP_TX2_SRC             0x00004C24U
#define CS35L41_ASP_TX3_SRC             0x00004C28U
#define CS35L41_ASP_TX4_SRC             0x00004C2CU
#define CS35L41_DSP1_RX1_SRC            0x00004C40U
#define CS35L41_DSP1_RX2_SRC            0x00004C44U
#define CS35L41_DSP1_RX3_SRC            0x00004C48U
#define CS35L41_DSP1_RX4_SRC            0x00004C4CU
#define CS35L41_DSP1_RX5_SRC            0x00004C50U
#define CS35L41_DSP1_RX6_SRC            0x00004C54U

#define CS35L41_AMP_DIG_VOL_CTRL        0x00006000U
#define CS35L41_AMP_GAIN_CTRL           0x00006C04U

#define CS35L41_IRQ1_CFG                0x00010000U
#define CS35L41_IRQ1_STATUS1            0x00010010U
#define CS35L41_IRQ1_STATUS2            0x00010014U
#define CS35L41_IRQ1_STATUS3            0x00010018U
#define CS35L41_IRQ1_STATUS4            0x0001001CU
#define CS35L41_IRQ1_RAW_STATUS1        0x00010090U
#define CS35L41_IRQ1_RAW_STATUS2        0x00010094U
#define CS35L41_IRQ1_RAW_STATUS3        0x00010098U
#define CS35L41_IRQ1_RAW_STATUS4        0x0001009CU
#define CS35L41_IRQ1_MASK1              0x00010110U
#define CS35L41_IRQ1_MASK2              0x00010114U
#define CS35L41_IRQ1_MASK3              0x00010118U
#define CS35L41_IRQ1_MASK4              0x0001011CU
#define CS35L41_IRQ1_DB3                0x00010318U

#define CS35L41_GPIO_STATUS1            0x00011000U
#define CS35L41_GPIO1_CTRL1             0x00011008U
#define CS35L41_GPIO2_CTRL1             0x0001100CU

#define CS35L41_DSP_MBOX_2              0x00013004U
#define CS35L41_DSP_VIRT1_MBOX_1        0x00013020U
#define CS35L41_CLOCK_DETECT_1          0x00014000U

// Halo DSP Memory & Control Space
#define CS35L41_DSP1_XMEM_PACK_0        0x02000000U
#define CS35L41_DSP1_XMEM_UNPACK24_0    0x02800000U
#define CS35L41_DSP1_CTRL_BASE          0x02B80000U
#define CS35L41_DSP1_CORE_SOFT_RESET    0x02B80010U
#define CS35L41_DSP1_RX1_RATE           0x02B80080U
#define CS35L41_DSP1_RX2_RATE           0x02B80088U
#define CS35L41_DSP1_RX3_RATE           0x02B80090U
#define CS35L41_DSP1_RX4_RATE           0x02B80098U
#define CS35L41_DSP1_RX5_RATE           0x02B800A0U
#define CS35L41_DSP1_RX6_RATE           0x02B800A8U
#define CS35L41_DSP1_RX7_RATE           0x02B800B0U
#define CS35L41_DSP1_RX8_RATE           0x02B800B8U
#define CS35L41_DSP1_TX1_RATE           0x02B80280U
#define CS35L41_DSP1_TX2_RATE           0x02B80288U
#define CS35L41_DSP1_TX3_RATE           0x02B80290U
#define CS35L41_DSP1_TX4_RATE           0x02B80298U
#define CS35L41_DSP1_TX5_RATE           0x02B802A0U
#define CS35L41_DSP1_TX6_RATE           0x02B802A8U
#define CS35L41_DSP1_TX7_RATE           0x02B802B0U
#define CS35L41_DSP1_TX8_RATE           0x02B802B8U
#define CS35L41_DSP1_CCM_CORE_CTRL      0x02BC1000U
#define CS35L41_DSP1_XM_ACCEL_PL0_PRI   0x02BC2020U
#define CS35L41_DSP1_YM_ACCEL_PL0_PRI   0x02BC20E0U
#define CS35L41_DSP1_MPU_XMEM_ACCESS_0  0x02BC3000U
#define CS35L41_DSP1_MPU_LOCK_CONFIG    0x02BC3140U
#define CS35L41_DSP1_YMEM_PACK_0        0x02C00000U
#define CS35L41_DSP1_YMEM_UNPACK24_0    0x03400000U
#define CS35L41_DSP1_PMEM_0             0x03800000U

// Constants & Masks
#define CS35L41_CHIP_ID                 0x00035A40U
#define CS35L41R_CHIP_ID                0x00035B40U
#define CS35L41_MTLREVID_MASK           0x0FU
#define CS35L41_REVID_B2                0xB2U
#define CS35L41_SOFTWARE_RESET          0x5A000000U

#define CS35L41_OTP_BOOT_DONE           0x00000002U
#define CS35L41_OTP_BOOT_ERR            0x80000000U
#define CS35L41_PLL_LOCK_BIT            0x00000002U

#define CS35L41_GLOBAL_EN_MASK          0x00000001U
#define CS35L41_AMP_EN_MASK             0x00000001U
#define CS35L41_BST_EN_MASK             0x00000030U
#define CS35L41_BST_EN_SHIFT            4U
#define CS35L41_BST_EN_DEFAULT          2U
#define CS35L41_VMON_EN_MASK            0x00001000U
#define CS35L41_IMON_EN_MASK            0x00002000U

#define CS35L41_PDN_DONE_MASK           0x00800000U
#define CS35L41_PUP_DONE_MASK           0x01000000U

#define CS35L41_HALO_CORE_EN            0x00000001U
#define CS35L41_HALO_CORE_RESET         0x00000200U
#define CS35L41_HALO_STATE_RUN          2U

#define CS35L41_MBOX_CMD_PAUSE          1U
#define CS35L41_MBOX_CMD_RESUME         2U
#define CS35L41_MBOX_STS_RUNNING        0U
#define CS35L41_MBOX_STS_PAUSED         1U

#define CS35L41_DEFAULT_GAIN_PCM        17U // +17.5 dB (matches 10431463 OEM .bin)
#define CS35L41_DEFAULT_GAIN_PDM        19U
#define CS35L41_SAFE_BYPASS_GAIN_REG    0x00000084U // +4.5 dB when DSP bypassed

#define CS35L41_GPIO1_HIZ               0U
#define CS35L41_GPIO1_GPIO              1U
#define CS35L41_GPIO1_MDSYNC            2U
#define CS35L41_GPIO2_HIZ               0U
#define CS35L41_GPIO2_GPIO              1U
#define CS35L41_GPIO2_INT_OPEN_DRAIN    2U

struct CS35L41RegVal {
    uint32_t reg;
    uint32_t val;
};

struct CS35L41OtpElem {
    uint32_t reg;
    uint8_t  shift;
    uint8_t  size;
};

static const CS35L41RegVal kCS35L41RevB2Errata[] = {
    { CS35L41_VIMON_SPKMON_RESYNC,    0x00000000U },
    { 0x00004310U,                    0x00000000U },
    { CS35L41_VPVBST_FS_SEL,          0x00000000U },
    { CS35L41_BSTCVRT_DCM_CTRL,       0x00000051U },
    { CS35L41_DSP1_YM_ACCEL_PL0_PRI,  0x00000000U },
    { CS35L41_DSP1_XM_ACCEL_PL0_PRI,  0x00000000U },
    { CS35L41_PWR_CTRL2,              0x00000000U },
    { CS35L41_AMP_GAIN_CTRL,          0x00000000U },
    { CS35L41_ASP_TX3_SRC,            0x00000000U },
    { CS35L41_ASP_TX4_SRC,            0x00000000U },
};

static const CS35L41RegVal kCS35L41FsErrata[] = {
    { CS35L41_DSP1_RX1_RATE, 0x00000001U },
    { CS35L41_DSP1_RX2_RATE, 0x00000001U },
    { CS35L41_DSP1_RX3_RATE, 0x00000001U },
    { CS35L41_DSP1_RX4_RATE, 0x00000001U },
    { CS35L41_DSP1_RX5_RATE, 0x00000001U },
    { CS35L41_DSP1_RX6_RATE, 0x00000001U },
    { CS35L41_DSP1_RX7_RATE, 0x00000001U },
    { CS35L41_DSP1_RX8_RATE, 0x00000001U },
    { CS35L41_DSP1_TX1_RATE, 0x00000001U },
    { CS35L41_DSP1_TX2_RATE, 0x00000001U },
    { CS35L41_DSP1_TX3_RATE, 0x00000001U },
    { CS35L41_DSP1_TX4_RATE, 0x00000001U },
    { CS35L41_DSP1_TX5_RATE, 0x00000001U },
    { CS35L41_DSP1_TX6_RATE, 0x00000001U },
    { CS35L41_DSP1_TX7_RATE, 0x00000001U },
    { CS35L41_DSP1_TX8_RATE, 0x00000001U },
};

// DSP-enabled playback routing (48 kHz I2S 32-bit slots, 3.072 MHz BCLK, VPMON internal boost)
static const CS35L41RegVal kCS35L41ConfigDsp[] = {
    { CS35L41_PLL_CLK_CTRL,     0x00000430U },
    { CS35L41_DSP_CLK_CTRL,     0x00000003U },
    { CS35L41_GLOBAL_CLK_CTRL,  0x00000003U },
    { CS35L41_SP_ENABLES,       0x00010001U },
    { CS35L41_SP_RATE_CTRL,     0x00000021U },
    { CS35L41_SP_FORMAT,        0x20200200U },
    { CS35L41_SP_HIZ_CTRL,      0x00000003U },
    { CS35L41_SP_TX_WL,         0x00000018U },
    { CS35L41_SP_RX_WL,         0x00000018U },
    { CS35L41_DAC_PCM1_SRC,     0x00000032U }, // DSP1TX1
    { CS35L41_ASP_TX1_SRC,      0x00000018U }, // VMON
    { CS35L41_ASP_TX2_SRC,      0x00000019U }, // IMON
    { CS35L41_ASP_TX3_SRC,      0x00000028U }, // VPMON
    { CS35L41_ASP_TX4_SRC,      0x00000029U }, // VBSTMON
    { CS35L41_DSP1_RX1_SRC,     0x00000008U }, // ASPRX1
    { CS35L41_DSP1_RX2_SRC,     0x00000008U }, // ASPRX1
    { CS35L41_DSP1_RX3_SRC,     0x00000018U }, // VMON
    { CS35L41_DSP1_RX4_SRC,     0x00000019U }, // IMON
    { CS35L41_DSP1_RX5_SRC,     0x00000028U }, // VPMON (INT_BOOST)
    { CS35L41_DSP1_RX6_SRC,     0x00000029U }, // VBSTMON
};

// Direct DAC fallback routing (used only if Halo DSP fails to boot)
static const CS35L41RegVal kCS35L41ConfigBypass[] = {
    { CS35L41_PLL_CLK_CTRL,     0x00000430U },
    { CS35L41_DSP_CLK_CTRL,     0x00000003U },
    { CS35L41_GLOBAL_CLK_CTRL,  0x00000003U },
    { CS35L41_SP_ENABLES,       0x00010000U },
    { CS35L41_SP_RATE_CTRL,     0x00000021U },
    { CS35L41_SP_FORMAT,        0x20200200U },
    { CS35L41_SP_HIZ_CTRL,      0x00000002U },
    { CS35L41_SP_TX_WL,         0x00000018U },
    { CS35L41_SP_RX_WL,         0x00000018U },
    { CS35L41_DAC_PCM1_SRC,     0x00000008U }, // ASPRX1 direct
};

static const uint8_t kCS35L41BstK1[4][5] = {
    { 0x24, 0x32, 0x32, 0x4F, 0x57 },
    { 0x24, 0x32, 0x32, 0x4F, 0x57 },
    { 0x40, 0x32, 0x32, 0x4F, 0x57 },
    { 0x40, 0x32, 0x32, 0x4F, 0x57 },
};

static const uint8_t kCS35L41BstK2[4][5] = {
    { 0x24, 0x49, 0x66, 0xA3, 0xEA },
    { 0x24, 0x49, 0x66, 0xA3, 0xEA },
    { 0x48, 0x49, 0x66, 0xA3, 0xEA },
    { 0x48, 0x49, 0x66, 0xA3, 0xEA },
};

static const uint8_t kCS35L41BstSlope[4] = { 0x75, 0x6B, 0x3B, 0x28 };

// Exact OTP maps from Linux cs35l41-lib.c
static const CS35L41OtpElem kCS35L41OtpMap1[] = {
    { 0x00002030,  0,  4 }, { 0x00002030,  7,  1 }, { 0x0000208C, 24,  6 },
    { 0x00002090, 14,  4 }, { 0x00002090, 10,  4 }, { 0x0000300C, 11,  4 },
    { 0x0000394C, 23,  2 }, { 0x00003950,  0,  7 }, { 0x00003950,  8,  7 },
    { 0x00003950, 16,  8 }, { 0x00003950, 24,  8 }, { 0x00003954,  0,  7 },
    { 0x00003954,  8,  7 }, { 0x00003954, 16,  8 }, { 0x00003954, 24,  8 },
    { 0x00003958,  0,  7 }, { 0x00003958,  8,  7 }, { 0x00003958, 16,  8 },
    { 0x00003958, 24,  8 }, { 0x0000395C,  0,  7 }, { 0x0000395C,  8,  7 },
    { 0x0000395C, 16,  8 }, { 0x0000395C, 24,  8 }, { 0x0000416C,  0,  8 },
    { 0x00004160,  0,  7 }, { 0x0000416C,  8,  8 }, { 0x00004160, 16, 10 },
    { 0x0000416C, 16, 12 }, { 0x0000416C, 28,  1 }, { 0x00004170,  0,  6 },
    { 0x00004170,  6,  1 }, { 0x00004170,  8,  6 }, { 0x00004170, 14,  1 },
    { 0x00004170, 16,  9 }, { 0x00004360,  0,  5 }, { 0x00004360,  6,  9 },
    { 0x00004448,  0,  8 }, { 0x00004448,  8,  8 }, { 0x00004448, 16,  8 },
    { 0x00004448, 24,  8 }, { 0x0000444C,  0,  3 },
    { 0x00006E30,  0,  5 }, { 0x00006E30,  8,  5 }, { 0x00006E30, 16,  5 }, { 0x00006E30, 24,  5 },
    { 0x00006E34,  0,  5 }, { 0x00006E34,  8,  5 }, { 0x00006E34, 16,  5 }, { 0x00006E34, 24,  5 },
    { 0x00006E38,  0,  5 }, { 0x00006E38,  8,  5 }, { 0x00006E38, 16,  5 }, { 0x00006E38, 24,  5 },
    { 0x00006E3C,  0,  5 }, { 0x00006E3C,  8,  5 }, { 0x00006E3C, 16,  5 }, { 0x00006E3C, 24,  5 },
    { 0x00006E40,  0,  5 }, { 0x00006E40,  8,  5 }, { 0x00006E40, 16,  5 }, { 0x00006E40, 24,  5 },
    { 0x00006E44,  0,  5 },
    { 0x00006E48,  0, 10 }, { 0x00006E48, 10, 10 }, { 0x00006E48, 20, 10 },
    { 0x00006E4C,  0, 10 }, { 0x00006E4C, 10, 10 }, { 0x00006E4C, 20, 10 },
    { 0x00006E50,  0, 10 }, { 0x00006E50, 10, 10 }, { 0x00006E50, 20, 10 },
    { 0x00006E54,  0, 10 }, { 0x00006E54, 10, 10 }, { 0x00006E54, 20, 10 },
    { 0x00006E58,  0, 10 }, { 0x00006E58, 10, 10 }, { 0x00006E58, 20, 10 },
    { 0x00006E5C,  0, 10 }, { 0x00006E5C, 10, 10 }, { 0x00006E5C, 20, 10 },
    { 0x00006E60,  0, 10 }, { 0x00006E60, 10, 10 }, { 0x00006E60, 20, 10 },
    { 0x00006E64,  0, 10 }, { 0x00007418,  7,  5 }, { 0x0000741C,  0,  5 },
    { 0x0000741C, 11,  4 }, { 0x0000741C, 19,  4 }, { 0x00007434, 17,  1 },
    { 0x00007434, 18,  7 }, { 0x00007068,  0,  9 }, { 0x0000410C,  7,  1 },
    { 0x0000400C,  0,  7 }, { 0x00000000,  0,  1 },
    { 0x00017040,  0,  8 }, { 0x00017040,  8,  8 }, { 0x00017040, 16,  8 },
    { 0x00017040, 24,  8 }, { 0x00017044,  0, 24 },
};

static const CS35L41OtpElem kCS35L41OtpMap2[] = {
    { 0x00002030,  0,  4 }, { 0x00002030,  7,  1 }, { 0x0000208C, 24,  6 },
    { 0x00002090, 14,  4 }, { 0x00002090, 10,  4 }, { 0x0000300C, 11,  4 },
    { 0x0000394C, 23,  2 }, { 0x00003950,  0,  7 }, { 0x00003950,  8,  7 },
    { 0x00003950, 16,  8 }, { 0x00003950, 24,  8 }, { 0x00003954,  0,  7 },
    { 0x00003954,  8,  7 }, { 0x00003954, 16,  8 }, { 0x00003954, 24,  8 },
    { 0x00003958,  0,  7 }, { 0x00003958,  8,  7 }, { 0x00003958, 16,  8 },
    { 0x00003958, 24,  8 }, { 0x0000395C,  0,  7 }, { 0x0000395C,  8,  7 },
    { 0x0000395C, 16,  8 }, { 0x0000395C, 24,  8 }, { 0x0000416C,  0,  8 },
    { 0x00004160,  0,  7 }, { 0x0000416C,  8,  8 }, { 0x00004160, 16, 10 },
    { 0x0000416C, 16, 12 }, { 0x0000416C, 28,  1 }, { 0x00004170,  0,  6 },
    { 0x00004170,  6,  1 }, { 0x00004170,  8,  6 }, { 0x00004170, 14,  1 },
    { 0x00004170, 16,  9 }, { 0x00004360,  0,  5 }, { 0x00004360,  6,  9 },
    { 0x00004448,  0,  8 }, { 0x00004448,  8,  8 }, { 0x00004448, 16,  8 },
    { 0x00004448, 24,  8 }, { 0x0000444C,  0,  3 },
    { 0x00006E30,  0,  5 }, { 0x00006E30,  8,  5 }, { 0x00006E30, 16,  5 }, { 0x00006E30, 24,  5 },
    { 0x00006E34,  0,  5 }, { 0x00006E34,  8,  5 }, { 0x00006E34, 16,  5 }, { 0x00006E34, 24,  5 },
    { 0x00006E38,  0,  5 }, { 0x00006E38,  8,  5 }, { 0x00006E38, 16,  5 }, { 0x00006E38, 24,  5 },
    { 0x00006E3C,  0,  5 }, { 0x00006E3C,  8,  5 }, { 0x00006E3C, 16,  5 }, { 0x00006E3C, 24,  5 },
    { 0x00006E40,  0,  5 }, { 0x00006E40,  8,  5 }, { 0x00006E40, 16,  5 }, { 0x00006E40, 24,  5 },
    { 0x00006E44,  0,  5 },
    { 0x00006E48,  0, 10 }, { 0x00006E48, 10, 10 }, { 0x00006E48, 20, 10 },
    { 0x00006E4C,  0, 10 }, { 0x00006E4C, 10, 10 }, { 0x00006E4C, 20, 10 },
    { 0x00006E50,  0, 10 }, { 0x00006E50, 10, 10 }, { 0x00006E50, 20, 10 },
    { 0x00006E54,  0, 10 }, { 0x00006E54, 10, 10 }, { 0x00006E54, 20, 10 },
    { 0x00006E58,  0, 10 }, { 0x00006E58, 10, 10 }, { 0x00006E58, 20, 10 },
    { 0x00006E5C,  0, 10 }, { 0x00006E5C, 10, 10 }, { 0x00006E5C, 20, 10 },
    { 0x00006E60,  0, 10 }, { 0x00006E60, 10, 10 }, { 0x00006E60, 20, 10 },
    { 0x00006E64,  0, 10 }, { 0x00007418,  7,  5 }, { 0x0000741C,  0,  5 },
    { 0x0000741C, 11,  4 }, { 0x0000741C, 19,  4 }, { 0x00007434, 17,  1 },
    { 0x00007434, 18,  7 }, { 0x00007068,  0,  9 }, { 0x0000410C,  7,  1 },
    { 0x0000400C,  0,  7 }, { 0x00004000, 11,  1 },
    { 0x00017040,  0,  8 }, { 0x00017040,  8,  8 }, { 0x00017040, 16,  8 },
    { 0x00017040, 24,  8 }, { 0x00017044,  0, 24 },
};

#endif // CS35L41_REGS_HPP
