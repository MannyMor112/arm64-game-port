; ModuleID = 'mini'
source_filename = "mini"
target datalayout = "e-m:e-p:64:64-i64:64-f80:128-n8:16:32:64-S128"

@_asm_program_counter = internal global i64 0
@cf = internal global i1 false
@pf = internal global i1 false
@az = internal global i1 false
@zf = internal global i1 false
@sf = internal global i1 false
@tf = internal global i1 false
@if = internal global i1 false
@df = internal global i1 false
@of = internal global i1 false
@iopl = internal global i2 0
@nt = internal global i1 false
@rf = internal global i1 false
@vm = internal global i1 false
@ac = internal global i1 false
@vif = internal global i1 false
@vip = internal global i1 false
@id = internal global i1 false
@rflags = internal global i64 0
@ss = internal global i16 0
@cs = internal global i16 0
@ds = internal global i16 0
@es = internal global i16 0
@fs = internal global i16 0
@gs = internal global i16 0
@st0 = internal global x86_fp80 0xK00000000000000000000
@st1 = internal global x86_fp80 0xK00000000000000000000
@st2 = internal global x86_fp80 0xK00000000000000000000
@st3 = internal global x86_fp80 0xK00000000000000000000
@st4 = internal global x86_fp80 0xK00000000000000000000
@st5 = internal global x86_fp80 0xK00000000000000000000
@st6 = internal global x86_fp80 0xK00000000000000000000
@st7 = internal global x86_fp80 0xK00000000000000000000
@fpu_stat_IE = internal global i1 false
@fpu_stat_DE = internal global i1 false
@fpu_stat_ZE = internal global i1 false
@fpu_stat_OE = internal global i1 false
@fpu_stat_UE = internal global i1 false
@fpu_stat_PE = internal global i1 false
@fpu_stat_SF = internal global i1 false
@fpu_stat_ES = internal global i1 false
@fpu_stat_C0 = internal global i1 false
@fpu_stat_C1 = internal global i1 false
@fpu_stat_C2 = internal global i1 false
@fpu_stat_C3 = internal global i1 false
@fpu_stat_TOP = internal global i3 0
@fpu_stat_B = internal global i1 false
@fpu_control_IM = internal global i1 false
@fpu_control_DM = internal global i1 false
@fpu_control_ZM = internal global i1 false
@fpu_control_OM = internal global i1 false
@fpu_control_UM = internal global i1 false
@fpu_control_PM = internal global i1 false
@fpu_control_PC = internal global i2 0
@fpu_control_RC = internal global i2 0
@fpu_control_X = internal global i1 false
@fp0 = internal global double 0.000000e+00
@fp1 = internal global double 0.000000e+00
@fp2 = internal global double 0.000000e+00
@fp3 = internal global double 0.000000e+00
@fp4 = internal global double 0.000000e+00
@fp5 = internal global double 0.000000e+00
@fp6 = internal global double 0.000000e+00
@fp7 = internal global double 0.000000e+00
@k0 = internal global i64 0
@k1 = internal global i64 0
@k2 = internal global i64 0
@k3 = internal global i64 0
@k4 = internal global i64 0
@k5 = internal global i64 0
@k6 = internal global i64 0
@k7 = internal global i64 0
@mm0 = internal global i64 0
@mm1 = internal global i64 0
@mm2 = internal global i64 0
@mm3 = internal global i64 0
@mm4 = internal global i64 0
@mm5 = internal global i64 0
@mm6 = internal global i64 0
@mm7 = internal global i64 0
@xmm0 = internal global i128 0
@xmm1 = internal global i128 0
@xmm2 = internal global i128 0
@xmm3 = internal global i128 0
@xmm4 = internal global i128 0
@xmm5 = internal global i128 0
@xmm6 = internal global i128 0
@xmm7 = internal global i128 0
@xmm8 = internal global i128 0
@xmm9 = internal global i128 0
@xmm10 = internal global i128 0
@xmm11 = internal global i128 0
@xmm12 = internal global i128 0
@xmm13 = internal global i128 0
@xmm14 = internal global i128 0
@xmm15 = internal global i128 0
@xmm16 = internal global i128 0
@xmm17 = internal global i128 0
@xmm18 = internal global i128 0
@xmm19 = internal global i128 0
@xmm20 = internal global i128 0
@xmm21 = internal global i128 0
@xmm22 = internal global i128 0
@xmm23 = internal global i128 0
@xmm24 = internal global i128 0
@xmm25 = internal global i128 0
@xmm26 = internal global i128 0
@xmm27 = internal global i128 0
@xmm28 = internal global i128 0
@xmm29 = internal global i128 0
@xmm30 = internal global i128 0
@xmm31 = internal global i128 0
@ymm0 = internal global i256 0
@ymm1 = internal global i256 0
@ymm2 = internal global i256 0
@ymm3 = internal global i256 0
@ymm4 = internal global i256 0
@ymm5 = internal global i256 0
@ymm6 = internal global i256 0
@ymm7 = internal global i256 0
@ymm8 = internal global i256 0
@ymm9 = internal global i256 0
@ymm10 = internal global i256 0
@ymm11 = internal global i256 0
@ymm12 = internal global i256 0
@ymm13 = internal global i256 0
@ymm14 = internal global i256 0
@ymm15 = internal global i256 0
@ymm16 = internal global i256 0
@ymm17 = internal global i256 0
@ymm18 = internal global i256 0
@ymm19 = internal global i256 0
@ymm20 = internal global i256 0
@ymm21 = internal global i256 0
@ymm22 = internal global i256 0
@ymm23 = internal global i256 0
@ymm24 = internal global i256 0
@ymm25 = internal global i256 0
@ymm26 = internal global i256 0
@ymm27 = internal global i256 0
@ymm28 = internal global i256 0
@ymm29 = internal global i256 0
@ymm30 = internal global i256 0
@ymm31 = internal global i256 0
@zmm0 = internal global i512 0
@zmm1 = internal global i512 0
@zmm2 = internal global i512 0
@zmm3 = internal global i512 0
@zmm4 = internal global i512 0
@zmm5 = internal global i512 0
@zmm6 = internal global i512 0
@zmm7 = internal global i512 0
@zmm8 = internal global i512 0
@zmm9 = internal global i512 0
@zmm10 = internal global i512 0
@zmm11 = internal global i512 0
@zmm12 = internal global i512 0
@zmm13 = internal global i512 0
@zmm14 = internal global i512 0
@zmm15 = internal global i512 0
@zmm16 = internal global i512 0
@zmm17 = internal global i512 0
@zmm18 = internal global i512 0
@zmm19 = internal global i512 0
@zmm20 = internal global i512 0
@zmm21 = internal global i512 0
@zmm22 = internal global i512 0
@zmm23 = internal global i512 0
@zmm24 = internal global i512 0
@zmm25 = internal global i512 0
@zmm26 = internal global i512 0
@zmm27 = internal global i512 0
@zmm28 = internal global i512 0
@zmm29 = internal global i512 0
@zmm30 = internal global i512 0
@zmm31 = internal global i512 0
@dr0 = internal global i64 0
@dr1 = internal global i64 0
@dr2 = internal global i64 0
@dr3 = internal global i64 0
@dr4 = internal global i64 0
@dr5 = internal global i64 0
@dr6 = internal global i64 0
@dr7 = internal global i64 0
@dr8 = internal global i64 0
@dr9 = internal global i64 0
@dr10 = internal global i64 0
@dr11 = internal global i64 0
@dr12 = internal global i64 0
@dr13 = internal global i64 0
@dr14 = internal global i64 0
@dr15 = internal global i64 0
@cr0 = internal global i64 0
@cr1 = internal global i64 0
@cr2 = internal global i64 0
@cr3 = internal global i64 0
@cr4 = internal global i64 0
@cr5 = internal global i64 0
@cr6 = internal global i64 0
@cr7 = internal global i64 0
@cr8 = internal global i64 0
@cr9 = internal global i64 0
@cr10 = internal global i64 0
@cr11 = internal global i64 0
@cr12 = internal global i64 0
@cr13 = internal global i64 0
@cr14 = internal global i64 0
@cr15 = internal global i64 0
@fpsw = internal global i64 0
@rax = internal global i64 0
@rcx = internal global i64 0
@rdx = internal global i64 0
@rbx = internal global i64 0
@rsp = internal global i64 0
@rbp = internal global i64 0
@rsi = internal global i64 0
@rdi = internal global i64 0
@r8 = internal global i64 0
@r9 = internal global i64 0
@r10 = internal global i64 0
@r11 = internal global i64 0
@r12 = internal global i64 0
@r13 = internal global i64 0
@r14 = internal global i64 0
@r15 = internal global i64 0
@rip = internal global i64 0
@riz = internal global i64 0

define i64 @function_2000001000() {
dec_label_pc_2000001000:

; 0x2000001000
  store volatile i64 137438957568, i64* @_asm_program_counter
  %0 = load i64, i64* @rsi
  %1 = load i64, i64* @rsi
  %2 = and i64 %0, %1
  store i1 false, i1* @az
  store i1 false, i1* @cf
  store i1 false, i1* @of
  %3 = icmp eq i64 %2, 0
  store i1 %3, i1* @zf
  %4 = icmp slt i64 %2, 0
  store i1 %4, i1* @sf
  %5 = trunc i64 %2 to i8
  %6 = call i8 @llvm.ctpop.i8(i8 %5)
  %7 = and i8 %6, 1
  %8 = icmp eq i8 %7, 0
  store i1 %8, i1* @pf

; 0x2000001003
  store volatile i64 137438957571, i64* @_asm_program_counter
  %9 = load i1, i1* @zf
  br i1 %9, label %10, label %dec_label_pc_2000001009

; <label>:10:                                     ; preds = %dec_label_pc_2000001000
  %11 = call i64 @function_20000011d0()
  br label %dec_label_pc_2000001009

dec_label_pc_2000001009:                          ; preds = %10, %dec_label_pc_2000001000

; 0x2000001009
  store volatile i64 137438957577, i64* @_asm_program_counter
  %12 = load i64, i64* @rdi
  %13 = add i64 %12, 1
  %14 = and i64 %12, 15
  %15 = add i64 %14, 1
  %16 = icmp ugt i64 %15, 15
  %17 = xor i64 %12, %13
  %18 = xor i64 1, %13
  %19 = and i64 %17, %18
  %20 = icmp slt i64 %19, 0
  store i1 %16, i1* @az
  store i1 %20, i1* @of
  %21 = icmp eq i64 %13, 0
  store i1 %21, i1* @zf
  %22 = icmp slt i64 %13, 0
  store i1 %22, i1* @sf
  %23 = trunc i64 %13 to i8
  %24 = call i8 @llvm.ctpop.i8(i8 %23)
  %25 = and i8 %24, 1
  %26 = icmp eq i8 %25, 0
  store i1 %26, i1* @pf
  store i64 %13, i64* @rdi

; 0x200000100c
  store volatile i64 137438957580, i64* @_asm_program_counter
  %27 = call i64 @function_20000011d0()
  store i64 %27, i64* @rax
  ret i64 undef
}

define i64 @function_2000001020() {
dec_label_pc_2000001020:

; 0x2000001020
  store volatile i64 137438957600, i64* @_asm_program_counter
  %0 = load i64, i64* @rsi
  %1 = trunc i64 %0 to i32
  %2 = zext i32 %1 to i64
  store i64 %2, i64* @r8

; 0x2000001023
  store volatile i64 137438957603, i64* @_asm_program_counter
  %3 = load i64, i64* @r8
  %4 = trunc i64 %3 to i32
  %5 = or i32 %4, 1
  store i1 false, i1* @az
  store i1 false, i1* @cf
  store i1 false, i1* @of
  %6 = icmp eq i32 %5, 0
  store i1 %6, i1* @zf
  %7 = icmp slt i32 %5, 0
  store i1 %7, i1* @sf
  %8 = trunc i32 %5 to i8
  %9 = call i8 @llvm.ctpop.i8(i8 %8)
  %10 = and i8 %9, 1
  %11 = icmp eq i8 %10, 0
  store i1 %11, i1* @pf
  %12 = zext i32 %5 to i64
  store i64 %12, i64* @r8

; 0x2000001027
  store volatile i64 137438957607, i64* @_asm_program_counter
  %13 = load i64, i64* @rdi
  store i64 %13, i64* @rax

; 0x200000102a
  store volatile i64 137438957610, i64* @_asm_program_counter
  %14 = load i64, i64* @rax
  %15 = load i1, i1* @of
  %16 = ashr i64 %14, 1
  %17 = icmp eq i64 %16, 0
  store i1 %17, i1* @zf
  %18 = icmp slt i64 %16, 0
  store i1 %18, i1* @sf
  %19 = trunc i64 %16 to i8
  %20 = call i8 @llvm.ctpop.i8(i8 %19)
  %21 = and i8 %20, 1
  %22 = icmp eq i8 %21, 0
  store i1 %22, i1* @pf
  store i64 %16, i64* @rax
  %23 = and i64 1, %14
  %24 = icmp ne i64 %23, 0
  store i1 %24, i1* @cf
  %25 = select i1 true, i1 false, i1 %15
  store i1 %25, i1* @of

; 0x200000102d
  store volatile i64 137438957613, i64* @_asm_program_counter
  %26 = load i64, i64* @rax
  store i64 %26, i64* @rcx

; 0x2000001030
  store volatile i64 137438957616, i64* @_asm_program_counter
  %27 = load i64, i64* @rcx
  %28 = load i64, i64* @rsi
  %29 = or i64 %27, %28
  store i1 false, i1* @az
  store i1 false, i1* @cf
  store i1 false, i1* @of
  %30 = icmp eq i64 %29, 0
  store i1 %30, i1* @zf
  %31 = icmp slt i64 %29, 0
  store i1 %31, i1* @sf
  %32 = trunc i64 %29 to i8
  %33 = call i8 @llvm.ctpop.i8(i8 %32)
  %34 = and i8 %33, 1
  %35 = icmp eq i8 %34, 0
  store i1 %35, i1* @pf
  store i64 %29, i64* @rcx

; 0x2000001033
  store volatile i64 137438957619, i64* @_asm_program_counter
  %36 = load i64, i64* @rsi
  %37 = or i64 %36, 1
  store i1 false, i1* @az
  store i1 false, i1* @cf
  store i1 false, i1* @of
  %38 = icmp eq i64 %37, 0
  store i1 %38, i1* @zf
  %39 = icmp slt i64 %37, 0
  store i1 %39, i1* @sf
  %40 = trunc i64 %37 to i8
  %41 = call i8 @llvm.ctpop.i8(i8 %40)
  %42 = and i8 %41, 1
  %43 = icmp eq i8 %42, 0
  store i1 %43, i1* @pf
  store i64 %37, i64* @rsi

; 0x2000001037
  store volatile i64 137438957623, i64* @_asm_program_counter
  %44 = load i64, i64* @rcx
  %45 = load i1, i1* @of
  %46 = lshr i64 %44, 32
  %47 = icmp eq i64 %46, 0
  store i1 %47, i1* @zf
  %48 = icmp slt i64 %46, 0
  store i1 %48, i1* @sf
  %49 = trunc i64 %46 to i8
  %50 = call i8 @llvm.ctpop.i8(i8 %49)
  %51 = and i8 %50, 1
  %52 = icmp eq i8 %51, 0
  store i1 %52, i1* @pf
  store i64 %46, i64* @rcx
  %53 = and i64 2147483648, %44
  %54 = icmp ne i64 %53, 0
  store i1 %54, i1* @cf
  %55 = icmp slt i64 %44, 0
  %56 = select i1 false, i1 %55, i1 %45
  store i1 %56, i1* @of

; 0x200000103b
  store volatile i64 137438957627, i64* @_asm_program_counter
  %57 = load i1, i1* @zf
  br i1 %57, label %dec_label_pc_200000104a, label %dec_label_pc_200000103d

dec_label_pc_200000103d:                          ; preds = %dec_label_pc_2000001020

; 0x200000103d
  store volatile i64 137438957629, i64* @_asm_program_counter
  %58 = load i64, i64* @rax
  %59 = ashr i64 %58, 63
  store i64 %59, i64* @rdx

; 0x200000103f
  store volatile i64 137438957631, i64* @_asm_program_counter
  %60 = load i64, i64* @rsi
  %61 = load i64, i64* @rax
  %62 = zext i64 %61 to i128
  %63 = load i64, i64* @rdx
  %64 = zext i64 %63 to i128
  %65 = shl i128 %64, 64
  %66 = or i128 %65, %62
  %67 = zext i64 %60 to i128
  %68 = sdiv i128 %66, %67
  %69 = trunc i128 %68 to i64
  store i64 %69, i64* @rax
  %70 = srem i128 %66, %67
  %71 = trunc i128 %70 to i64
  store i64 %71, i64* @rdx

; 0x2000001042
  store volatile i64 137438957634, i64* @_asm_program_counter
  %72 = load i64, i64* @rdx
  store i64 %72, i64* @rcx

; 0x2000001045
  store volatile i64 137438957637, i64* @_asm_program_counter
  %73 = load i64, i64* @rax
  store i64 %73, i64* @rsi

; 0x2000001048
  store volatile i64 137438957640, i64* @_asm_program_counter
  br label %dec_label_pc_2000001052

dec_label_pc_200000104a:                          ; preds = %dec_label_pc_2000001020

; 0x200000104a
  store volatile i64 137438957642, i64* @_asm_program_counter
  %74 = load i64, i64* @rdx
  %75 = trunc i64 %74 to i32
  %76 = load i64, i64* @rdx
  %77 = trunc i64 %76 to i32
  %78 = xor i32 %75, %77
  store i1 false, i1* @az
  store i1 false, i1* @cf
  store i1 false, i1* @of
  %79 = icmp eq i32 %78, 0
  store i1 %79, i1* @zf
  %80 = icmp slt i32 %78, 0
  store i1 %80, i1* @sf
  %81 = trunc i32 %78 to i8
  %82 = call i8 @llvm.ctpop.i8(i8 %81)
  %83 = and i8 %82, 1
  %84 = icmp eq i8 %83, 0
  store i1 %84, i1* @pf
  %85 = zext i32 %78 to i64
  store i64 %85, i64* @rdx

; 0x200000104c
  store volatile i64 137438957644, i64* @_asm_program_counter
  %86 = load i64, i64* @rsi
  %87 = trunc i64 %86 to i32
  %88 = load i64, i64* @rax
  %89 = trunc i64 %88 to i32
  %90 = zext i32 %89 to i64
  %91 = load i64, i64* @rdx
  %92 = trunc i64 %91 to i32
  %93 = zext i32 %92 to i64
  %94 = shl i64 %93, 32
  %95 = or i64 %94, %90
  %96 = zext i32 %87 to i64
  %97 = udiv i64 %95, %96
  %98 = trunc i64 %97 to i32
  %99 = zext i32 %98 to i64
  store i64 %99, i64* @rax
  %100 = urem i64 %95, %96
  %101 = trunc i64 %100 to i32
  %102 = zext i32 %101 to i64
  store i64 %102, i64* @rdx

; 0x200000104e
  store volatile i64 137438957646, i64* @_asm_program_counter
  %103 = load i64, i64* @rdx
  %104 = trunc i64 %103 to i32
  %105 = zext i32 %104 to i64
  store i64 %105, i64* @rcx

; 0x2000001050
  store volatile i64 137438957648, i64* @_asm_program_counter
  %106 = load i64, i64* @rax
  %107 = trunc i64 %106 to i32
  %108 = zext i32 %107 to i64
  store i64 %108, i64* @rsi
  br label %dec_label_pc_2000001052

dec_label_pc_2000001052:                          ; preds = %dec_label_pc_200000104a, %dec_label_pc_200000103d

; 0x2000001052
  store volatile i64 137438957650, i64* @_asm_program_counter
  %109 = load i64, i64* @rdi
  %110 = trunc i64 %109 to i32
  %111 = load i1, i1* @of
  %112 = ashr i32 %110, 1
  %113 = icmp eq i32 %112, 0
  store i1 %113, i1* @zf
  %114 = icmp slt i32 %112, 0
  store i1 %114, i1* @sf
  %115 = trunc i32 %112 to i8
  %116 = call i8 @llvm.ctpop.i8(i8 %115)
  %117 = and i8 %116, 1
  %118 = icmp eq i8 %117, 0
  store i1 %118, i1* @pf
  %119 = zext i32 %112 to i64
  store i64 %119, i64* @rdi
  %120 = and i32 1, %110
  %121 = icmp ne i32 %120, 0
  store i1 %121, i1* @cf
  %122 = select i1 true, i1 false, i1 %111
  store i1 %122, i1* @of

; 0x2000001054
  store volatile i64 137438957652, i64* @_asm_program_counter
  %123 = load i64, i64* @rdi
  %124 = trunc i64 %123 to i32
  %125 = zext i32 %124 to i64
  store i64 %125, i64* @rax

; 0x2000001056
  store volatile i64 137438957654, i64* @_asm_program_counter
  %126 = load i64, i64* @rax
  %127 = trunc i64 %126 to i32
  %128 = ashr i32 %127, 31
  %129 = zext i32 %128 to i64
  store i64 %129, i64* @rdx

; 0x2000001057
  store volatile i64 137438957655, i64* @_asm_program_counter
  %130 = load i64, i64* @r8
  %131 = trunc i64 %130 to i32
  %132 = load i64, i64* @rax
  %133 = trunc i64 %132 to i32
  %134 = zext i32 %133 to i64
  %135 = load i64, i64* @rdx
  %136 = trunc i64 %135 to i32
  %137 = zext i32 %136 to i64
  %138 = shl i64 %137, 32
  %139 = or i64 %138, %134
  %140 = zext i32 %131 to i64
  %141 = sdiv i64 %139, %140
  %142 = trunc i64 %141 to i32
  %143 = zext i32 %142 to i64
  store i64 %143, i64* @rax
  %144 = srem i64 %139, %140
  %145 = trunc i64 %144 to i32
  %146 = zext i32 %145 to i64
  store i64 %146, i64* @rdx

; 0x200000105a
  store volatile i64 137438957658, i64* @_asm_program_counter
  %147 = load i64, i64* @rsi
  store i64 %147, i64* @rdi

; 0x200000105d
  store volatile i64 137438957661, i64* @_asm_program_counter
  %148 = load i64, i64* @rdi
  %149 = load i1, i1* @of
  %150 = shl i64 %148, 5
  %151 = icmp eq i64 %150, 0
  store i1 %151, i1* @zf
  %152 = icmp slt i64 %150, 0
  store i1 %152, i1* @sf
  %153 = trunc i64 %150 to i8
  %154 = call i8 @llvm.ctpop.i8(i8 %153)
  %155 = and i8 %154, 1
  %156 = icmp eq i8 %155, 0
  store i1 %156, i1* @pf
  store i64 %150, i64* @rdi
  %157 = shl i64 %148, 4
  %158 = lshr i64 %157, 63
  %159 = trunc i64 %158 to i1
  store i1 %159, i1* @cf
  %160 = lshr i64 %150, 63
  %161 = icmp ne i64 %160, %158
  %162 = select i1 false, i1 %161, i1 %149
  store i1 %162, i1* @of

; 0x2000001061
  store volatile i64 137438957665, i64* @_asm_program_counter
  %163 = load i64, i64* @rdi
  %164 = load i64, i64* @rsi
  %165 = sub i64 %163, %164
  %166 = and i64 %163, 15
  %167 = and i64 %164, 15
  %168 = sub i64 %166, %167
  %169 = icmp ugt i64 %168, 15
  %170 = icmp ult i64 %163, %164
  %171 = xor i64 %163, %164
  %172 = xor i64 %163, %165
  %173 = and i64 %171, %172
  %174 = icmp slt i64 %173, 0
  store i1 %169, i1* @az
  store i1 %170, i1* @cf
  store i1 %174, i1* @of
  %175 = icmp eq i64 %165, 0
  store i1 %175, i1* @zf
  %176 = icmp slt i64 %165, 0
  store i1 %176, i1* @sf
  %177 = trunc i64 %165 to i8
  %178 = call i8 @llvm.ctpop.i8(i8 %177)
  %179 = and i8 %178, 1
  %180 = icmp eq i8 %179, 0
  store i1 %180, i1* @pf
  store i64 %165, i64* @rdi

; 0x2000001064
  store volatile i64 137438957668, i64* @_asm_program_counter
  %181 = load i64, i64* @rdi
  %182 = load i64, i64* @rcx
  %183 = add i64 %181, %182
  %184 = and i64 %181, 15
  %185 = and i64 %182, 15
  %186 = add i64 %184, %185
  %187 = icmp ugt i64 %186, 15
  %188 = icmp ult i64 %183, %181
  %189 = xor i64 %181, %183
  %190 = xor i64 %182, %183
  %191 = and i64 %189, %190
  %192 = icmp slt i64 %191, 0
  store i1 %187, i1* @az
  store i1 %188, i1* @cf
  store i1 %192, i1* @of
  %193 = icmp eq i64 %183, 0
  store i1 %193, i1* @zf
  %194 = icmp slt i64 %183, 0
  store i1 %194, i1* @sf
  %195 = trunc i64 %183 to i8
  %196 = call i8 @llvm.ctpop.i8(i8 %195)
  %197 = and i8 %196, 1
  %198 = icmp eq i8 %197, 0
  store i1 %198, i1* @pf
  store i64 %183, i64* @rdi

; 0x2000001067
  store volatile i64 137438957671, i64* @_asm_program_counter
  %199 = load i64, i64* @rdi
  %200 = load i64, i64* @rax
  %201 = mul i64 %200, 8
  %202 = add i64 %199, %201
  store i64 %202, i64* @rcx

; 0x200000106b
  store volatile i64 137438957675, i64* @_asm_program_counter
  %203 = load i64, i64* @rcx
  %204 = load i64, i64* @rax
  %205 = sub i64 %203, %204
  %206 = and i64 %203, 15
  %207 = and i64 %204, 15
  %208 = sub i64 %206, %207
  %209 = icmp ugt i64 %208, 15
  %210 = icmp ult i64 %203, %204
  %211 = xor i64 %203, %204
  %212 = xor i64 %203, %205
  %213 = and i64 %211, %212
  %214 = icmp slt i64 %213, 0
  store i1 %209, i1* @az
  store i1 %210, i1* @cf
  store i1 %214, i1* @of
  %215 = icmp eq i64 %205, 0
  store i1 %215, i1* @zf
  %216 = icmp slt i64 %205, 0
  store i1 %216, i1* @sf
  %217 = trunc i64 %205 to i8
  %218 = call i8 @llvm.ctpop.i8(i8 %217)
  %219 = and i8 %218, 1
  %220 = icmp eq i8 %219, 0
  store i1 %220, i1* @pf
  store i64 %205, i64* @rcx

; 0x200000106e
  store volatile i64 137438957678, i64* @_asm_program_counter
  %221 = load i64, i64* @rcx
  %222 = load i64, i64* @rdx
  %223 = add i64 %221, %222
  %224 = and i64 %221, 15
  %225 = and i64 %222, 15
  %226 = add i64 %224, %225
  %227 = icmp ugt i64 %226, 15
  %228 = icmp ult i64 %223, %221
  %229 = xor i64 %221, %223
  %230 = xor i64 %222, %223
  %231 = and i64 %229, %230
  %232 = icmp slt i64 %231, 0
  store i1 %227, i1* @az
  store i1 %228, i1* @cf
  store i1 %232, i1* @of
  %233 = icmp eq i64 %223, 0
  store i1 %233, i1* @zf
  %234 = icmp slt i64 %223, 0
  store i1 %234, i1* @sf
  %235 = trunc i64 %223 to i8
  %236 = call i8 @llvm.ctpop.i8(i8 %235)
  %237 = and i8 %236, 1
  %238 = icmp eq i8 %237, 0
  store i1 %238, i1* @pf
  store i64 %223, i64* @rcx

; 0x2000001071
  store volatile i64 137438957681, i64* @_asm_program_counter
  %239 = load i64, i64* @rcx
  store i64 %239, i64* @rax

; 0x2000001074
  store volatile i64 137438957684, i64* @_asm_program_counter
  ret i64 undef
}

define i64 @function_2000001080() {
dec_label_pc_2000001080:

; 0x2000001080
  store volatile i64 137438957696, i64* @_asm_program_counter
  %0 = load i64, i64* @rdi
  %1 = trunc i64 %0 to i32
  %2 = and i32 %1, 7
  store i1 false, i1* @az
  store i1 false, i1* @cf
  store i1 false, i1* @of
  %3 = icmp eq i32 %2, 0
  store i1 %3, i1* @zf
  %4 = icmp slt i32 %2, 0
  store i1 %4, i1* @sf
  %5 = trunc i32 %2 to i8
  %6 = call i8 @llvm.ctpop.i8(i8 %5)
  %7 = and i8 %6, 1
  %8 = icmp eq i8 %7, 0
  store i1 %8, i1* @pf
  %9 = zext i32 %2 to i64
  store i64 %9, i64* @rdi

; 0x2000001083
  store volatile i64 137438957699, i64* @_asm_program_counter
  store i64 137438954720, i64* @rax

; 0x200000108a
  store volatile i64 137438957706, i64* @_asm_program_counter
  %10 = load i64, i64* @rax
  %11 = load i64, i64* @rdi
  %12 = add i64 %10, %11
  %13 = and i64 %10, 15
  %14 = and i64 %11, 15
  %15 = add i64 %13, %14
  %16 = icmp ugt i64 %15, 15
  %17 = icmp ult i64 %12, %10
  %18 = xor i64 %10, %12
  %19 = xor i64 %11, %12
  %20 = and i64 %18, %19
  %21 = icmp slt i64 %20, 0
  store i1 %16, i1* @az
  store i1 %17, i1* @cf
  store i1 %21, i1* @of
  %22 = icmp eq i64 %12, 0
  store i1 %22, i1* @zf
  %23 = icmp slt i64 %12, 0
  store i1 %23, i1* @sf
  %24 = trunc i64 %12 to i8
  %25 = call i8 @llvm.ctpop.i8(i8 %24)
  %26 = and i8 %25, 1
  %27 = icmp eq i8 %26, 0
  store i1 %27, i1* @pf
  store i64 %12, i64* @rax

; 0x200000108d
  store volatile i64 137438957709, i64* @_asm_program_counter
  %28 = load i64, i64* @rax
  %29 = inttoptr i64 %28 to i8*
  %30 = load i8, i8* %29
  %31 = sext i8 %30 to i64
  store i64 %31, i64* @rax

; 0x2000001090
  store volatile i64 137438957712, i64* @_asm_program_counter
  %32 = load i64, i64* @rsi
  %33 = trunc i64 %32 to i16
  %34 = sext i16 %33 to i64
  store i64 %34, i64* @rcx

; 0x2000001093
  store volatile i64 137438957715, i64* @_asm_program_counter
  %35 = load i64, i64* @rax
  %36 = load i64, i64* @rcx
  %37 = mul i64 %36, 8
  %38 = add i64 %35, %37
  store i64 %38, i64* @rax

; 0x2000001097
  store volatile i64 137438957719, i64* @_asm_program_counter
  ret i64 undef
}

define i64 @function_20000010a0() {
dec_label_pc_20000010a0:

; 0x20000010a0
  store volatile i64 137438957728, i64* @_asm_program_counter
  store i64 3353953467947191203, i64* @rcx

; 0x20000010aa
  store volatile i64 137438957738, i64* @_asm_program_counter
  %0 = load i64, i64* @rdi
  store i64 %0, i64* @rax

; 0x20000010ad
  store volatile i64 137438957741, i64* @_asm_program_counter
  %1 = load i64, i64* @rcx
  %2 = load i64, i64* @rax
  %3 = zext i64 %1 to i128
  %4 = zext i64 %2 to i128
  %5 = mul i128 %3, %4
  %6 = trunc i128 %5 to i64
  %7 = lshr i128 %5, 64
  %8 = trunc i128 %7 to i64
  %9 = icmp ne i64 %8, 0
  store i64 %6, i64* @rax
  store i64 %8, i64* @rdx
  store i1 %9, i1* @of
  store i1 %9, i1* @cf

; 0x20000010b0
  store volatile i64 137438957744, i64* @_asm_program_counter
  %10 = load i64, i64* @rdx
  %11 = load i1, i1* @of
  %12 = lshr i64 %10, 1
  %13 = icmp eq i64 %12, 0
  store i1 %13, i1* @zf
  %14 = icmp slt i64 %12, 0
  store i1 %14, i1* @sf
  %15 = trunc i64 %12 to i8
  %16 = call i8 @llvm.ctpop.i8(i8 %15)
  %17 = and i8 %16, 1
  %18 = icmp eq i8 %17, 0
  store i1 %18, i1* @pf
  store i64 %12, i64* @rdx
  %19 = and i64 1, %10
  %20 = icmp ne i64 %19, 0
  store i1 %20, i1* @cf
  %21 = icmp slt i64 %10, 0
  %22 = select i1 true, i1 %21, i1 %11
  store i1 %22, i1* @of

; 0x20000010b3
  store volatile i64 137438957747, i64* @_asm_program_counter
  %23 = load i64, i64* @rdx
  %24 = load i64, i64* @rdx
  %25 = mul i64 %24, 4
  %26 = add i64 %23, %25
  store i64 %26, i64* @rax

; 0x20000010b7
  store volatile i64 137438957751, i64* @_asm_program_counter
  %27 = load i64, i64* @rdx
  %28 = load i64, i64* @rax
  %29 = mul i64 %28, 2
  %30 = add i64 %27, %29
  store i64 %30, i64* @rax

; 0x20000010bb
  store volatile i64 137438957755, i64* @_asm_program_counter
  %31 = load i64, i64* @rdi
  %32 = load i64, i64* @rax
  %33 = sub i64 %31, %32
  %34 = and i64 %31, 15
  %35 = and i64 %32, 15
  %36 = sub i64 %34, %35
  %37 = icmp ugt i64 %36, 15
  %38 = icmp ult i64 %31, %32
  %39 = xor i64 %31, %32
  %40 = xor i64 %31, %33
  %41 = and i64 %39, %40
  %42 = icmp slt i64 %41, 0
  store i1 %37, i1* @az
  store i1 %38, i1* @cf
  store i1 %42, i1* @of
  %43 = icmp eq i64 %33, 0
  store i1 %43, i1* @zf
  %44 = icmp slt i64 %33, 0
  store i1 %44, i1* @sf
  %45 = trunc i64 %33 to i8
  %46 = call i8 @llvm.ctpop.i8(i8 %45)
  %47 = and i8 %46, 1
  %48 = icmp eq i8 %47, 0
  store i1 %48, i1* @pf
  store i64 %33, i64* @rdi

; 0x20000010be
  store volatile i64 137438957758, i64* @_asm_program_counter
  %49 = load i64, i64* @rdi
  %50 = sub i64 %49, 9
  %51 = and i64 %49, 15
  %52 = sub i64 %51, 9
  %53 = icmp ugt i64 %52, 15
  %54 = icmp ult i64 %49, 9
  %55 = xor i64 %49, 9
  %56 = xor i64 %49, %50
  %57 = and i64 %55, %56
  %58 = icmp slt i64 %57, 0
  store i1 %53, i1* @az
  store i1 %54, i1* @cf
  store i1 %58, i1* @of
  %59 = icmp eq i64 %50, 0
  store i1 %59, i1* @zf
  %60 = icmp slt i64 %50, 0
  store i1 %60, i1* @sf
  %61 = trunc i64 %50 to i8
  %62 = call i8 @llvm.ctpop.i8(i8 %61)
  %63 = and i8 %62, 1
  %64 = icmp eq i8 %63, 0
  store i1 %64, i1* @pf

; 0x20000010c2
  store volatile i64 137438957762, i64* @_asm_program_counter
  %65 = load i1, i1* @cf
  %66 = load i1, i1* @zf
  %67 = or i1 %65, %66
  %68 = xor i1 %67, true
  br i1 %68, label %dec_label_pc_200000111e, label %dec_label_pc_20000010c4

dec_label_pc_20000010c4:                          ; preds = %dec_label_pc_20000010a0

; 0x20000010c4
  store volatile i64 137438957764, i64* @_asm_program_counter
  store i64 137438954680, i64* @rax

; 0x20000010cb
  store volatile i64 137438957771, i64* @_asm_program_counter
  %69 = load i64, i64* @rax
  %70 = load i64, i64* @rdi
  %71 = mul i64 %70, 4
  %72 = add i64 %69, %71
  %73 = inttoptr i64 %72 to i32*
  %74 = load i32, i32* %73
  %75 = sext i32 %74 to i64
  store i64 %75, i64* @rcx

; 0x20000010cf
  store volatile i64 137438957775, i64* @_asm_program_counter
  %76 = load i64, i64* @rcx
  %77 = load i64, i64* @rax
  %78 = add i64 %76, %77
  %79 = and i64 %76, 15
  %80 = and i64 %77, 15
  %81 = add i64 %79, %80
  %82 = icmp ugt i64 %81, 15
  %83 = icmp ult i64 %78, %76
  %84 = xor i64 %76, %78
  %85 = xor i64 %77, %78
  %86 = and i64 %84, %85
  %87 = icmp slt i64 %86, 0
  store i1 %82, i1* @az
  store i1 %83, i1* @cf
  store i1 %87, i1* @of
  %88 = icmp eq i64 %78, 0
  store i1 %88, i1* @zf
  %89 = icmp slt i64 %78, 0
  store i1 %89, i1* @sf
  %90 = trunc i64 %78 to i8
  %91 = call i8 @llvm.ctpop.i8(i8 %90)
  %92 = and i8 %91, 1
  %93 = icmp eq i8 %92, 0
  store i1 %93, i1* @pf
  store i64 %78, i64* @rcx

; 0x20000010d2
  store volatile i64 137438957778, i64* @_asm_program_counter
  ret i64 undef

dec_label_pc_20000010d4:                          ; No predecessors!

; 0x20000010d4
  store volatile i64 137438957780, i64* @_asm_program_counter
  %94 = load i64, i64* @rsi
  %95 = add i64 %94, 3
  %96 = and i64 %94, 15
  %97 = add i64 %96, 3
  %98 = icmp ugt i64 %97, 15
  %99 = icmp ult i64 %95, %94
  %100 = xor i64 %94, %95
  %101 = xor i64 3, %95
  %102 = and i64 %100, %101
  %103 = icmp slt i64 %102, 0
  store i1 %98, i1* @az
  store i1 %99, i1* @cf
  store i1 %103, i1* @of
  %104 = icmp eq i64 %95, 0
  store i1 %104, i1* @zf
  %105 = icmp slt i64 %95, 0
  store i1 %105, i1* @sf
  %106 = trunc i64 %95 to i8
  %107 = call i8 @llvm.ctpop.i8(i8 %106)
  %108 = and i8 %107, 1
  %109 = icmp eq i8 %108, 0
  store i1 %109, i1* @pf
  store i64 %95, i64* @rsi

; 0x20000010d8
  store volatile i64 137438957784, i64* @_asm_program_counter
  %110 = load i64, i64* @rsi
  store i64 %110, i64* @rax

; 0x20000010db
  store volatile i64 137438957787, i64* @_asm_program_counter
  ret i64 undef

dec_label_pc_20000010dc:                          ; No predecessors!

; 0x20000010dc
  store volatile i64 137438957788, i64* @_asm_program_counter
  %111 = load i64, i64* @rsi
  %112 = xor i64 %111, 85
  store i1 false, i1* @az
  store i1 false, i1* @cf
  store i1 false, i1* @of
  %113 = icmp eq i64 %112, 0
  store i1 %113, i1* @zf
  %114 = icmp slt i64 %112, 0
  store i1 %114, i1* @sf
  %115 = trunc i64 %112 to i8
  %116 = call i8 @llvm.ctpop.i8(i8 %115)
  %117 = and i8 %116, 1
  %118 = icmp eq i8 %117, 0
  store i1 %118, i1* @pf
  store i64 %112, i64* @rsi

; 0x20000010e0
  store volatile i64 137438957792, i64* @_asm_program_counter
  %119 = load i64, i64* @rsi
  store i64 %119, i64* @rax

; 0x20000010e3
  store volatile i64 137438957795, i64* @_asm_program_counter
  ret i64 undef

dec_label_pc_20000010e4:                          ; No predecessors!

; 0x20000010e4
  store volatile i64 137438957796, i64* @_asm_program_counter
  %120 = load i64, i64* @rsi
  %121 = load i1, i1* @of
  %122 = shl i64 %120, 7
  %123 = icmp eq i64 %122, 0
  store i1 %123, i1* @zf
  %124 = icmp slt i64 %122, 0
  store i1 %124, i1* @sf
  %125 = trunc i64 %122 to i8
  %126 = call i8 @llvm.ctpop.i8(i8 %125)
  %127 = and i8 %126, 1
  %128 = icmp eq i8 %127, 0
  store i1 %128, i1* @pf
  store i64 %122, i64* @rsi
  %129 = shl i64 %120, 6
  %130 = lshr i64 %129, 63
  %131 = trunc i64 %130 to i1
  store i1 %131, i1* @cf
  %132 = lshr i64 %122, 63
  %133 = icmp ne i64 %132, %130
  %134 = select i1 false, i1 %133, i1 %121
  store i1 %134, i1* @of

; 0x20000010e8
  store volatile i64 137438957800, i64* @_asm_program_counter
  %135 = load i64, i64* @rsi
  store i64 %135, i64* @rax

; 0x20000010eb
  store volatile i64 137438957803, i64* @_asm_program_counter
  ret i64 undef

dec_label_pc_20000010ec:                          ; No predecessors!

; 0x20000010ec
  store volatile i64 137438957804, i64* @_asm_program_counter
  %136 = load i64, i64* @rsi
  %137 = load i64, i64* @rsi
  %138 = mul i64 %137, 4
  %139 = add i64 %136, %138
  store i64 %139, i64* @rax

; 0x20000010f0
  store volatile i64 137438957808, i64* @_asm_program_counter
  ret i64 undef

dec_label_pc_20000010f1:                          ; No predecessors!

; 0x20000010f1
  store volatile i64 137438957809, i64* @_asm_program_counter
  %140 = load i64, i64* @rsi
  %141 = load i64, i64* inttoptr (i64 137438966016 to i64*)
  %142 = add i64 %140, %141
  %143 = and i64 %140, 15
  %144 = and i64 %141, 15
  %145 = add i64 %143, %144
  %146 = icmp ugt i64 %145, 15
  %147 = icmp ult i64 %142, %140
  %148 = xor i64 %140, %142
  %149 = xor i64 %141, %142
  %150 = and i64 %148, %149
  %151 = icmp slt i64 %150, 0
  store i1 %146, i1* @az
  store i1 %147, i1* @cf
  store i1 %151, i1* @of
  %152 = icmp eq i64 %142, 0
  store i1 %152, i1* @zf
  %153 = icmp slt i64 %142, 0
  store i1 %153, i1* @sf
  %154 = trunc i64 %142 to i8
  %155 = call i8 @llvm.ctpop.i8(i8 %154)
  %156 = and i8 %155, 1
  %157 = icmp eq i8 %156, 0
  store i1 %157, i1* @pf
  store i64 %142, i64* @rsi

; 0x20000010f8
  store volatile i64 137438957816, i64* @_asm_program_counter
  %158 = load i64, i64* @rsi
  store i64 %158, i64* @rax

; 0x20000010fb
  store volatile i64 137438957819, i64* @_asm_program_counter
  ret i64 undef

dec_label_pc_20000010fc:                          ; No predecessors!

; 0x20000010fc
  store volatile i64 137438957820, i64* @_asm_program_counter
  %159 = load i64, i64* @rsi
  %160 = add i64 %159, -99
  %161 = and i64 %159, 15
  %162 = add i64 %161, 13
  %163 = icmp ugt i64 %162, 15
  %164 = icmp ult i64 %160, %159
  %165 = xor i64 %159, %160
  %166 = xor i64 -99, %160
  %167 = and i64 %165, %166
  %168 = icmp slt i64 %167, 0
  store i1 %163, i1* @az
  store i1 %164, i1* @cf
  store i1 %168, i1* @of
  %169 = icmp eq i64 %160, 0
  store i1 %169, i1* @zf
  %170 = icmp slt i64 %160, 0
  store i1 %170, i1* @sf
  %171 = trunc i64 %160 to i8
  %172 = call i8 @llvm.ctpop.i8(i8 %171)
  %173 = and i8 %172, 1
  %174 = icmp eq i8 %173, 0
  store i1 %174, i1* @pf
  store i64 %160, i64* @rsi

; 0x2000001100
  store volatile i64 137438957824, i64* @_asm_program_counter
  %175 = load i64, i64* @rsi
  store i64 %175, i64* @rax

; 0x2000001103
  store volatile i64 137438957827, i64* @_asm_program_counter
  ret i64 undef

dec_label_pc_2000001104:                          ; No predecessors!

; 0x2000001104
  store volatile i64 137438957828, i64* @_asm_program_counter
  %176 = load i64, i64* @rsi
  %177 = load i1, i1* @of
  %178 = lshr i64 %176, 3
  %179 = icmp eq i64 %178, 0
  store i1 %179, i1* @zf
  %180 = icmp slt i64 %178, 0
  store i1 %180, i1* @sf
  %181 = trunc i64 %178 to i8
  %182 = call i8 @llvm.ctpop.i8(i8 %181)
  %183 = and i8 %182, 1
  %184 = icmp eq i8 %183, 0
  store i1 %184, i1* @pf
  store i64 %178, i64* @rsi
  %185 = and i64 4, %176
  %186 = icmp ne i64 %185, 0
  store i1 %186, i1* @cf
  %187 = icmp slt i64 %176, 0
  %188 = select i1 false, i1 %187, i1 %177
  store i1 %188, i1* @of

; 0x2000001108
  store volatile i64 137438957832, i64* @_asm_program_counter
  %189 = load i64, i64* @rsi
  store i64 %189, i64* @rax

; 0x200000110b
  store volatile i64 137438957835, i64* @_asm_program_counter
  ret i64 undef

dec_label_pc_200000110c:                          ; No predecessors!

; 0x200000110c
  store volatile i64 137438957836, i64* @_asm_program_counter
  %190 = load i64, i64* @rsi
  %191 = xor i64 %190, -1
  store i64 %191, i64* @rsi

; 0x200000110f
  store volatile i64 137438957839, i64* @_asm_program_counter
  %192 = load i64, i64* @rsi
  store i64 %192, i64* @rax

; 0x2000001112
  store volatile i64 137438957842, i64* @_asm_program_counter
  ret i64 undef

dec_label_pc_2000001113:                          ; No predecessors!

; 0x2000001113
  store volatile i64 137438957843, i64* @_asm_program_counter
  %193 = load i64, i64* @rsi
  %194 = or i64 %193, 61680
  store i1 false, i1* @az
  store i1 false, i1* @cf
  store i1 false, i1* @of
  %195 = icmp eq i64 %194, 0
  store i1 %195, i1* @zf
  %196 = icmp slt i64 %194, 0
  store i1 %196, i1* @sf
  %197 = trunc i64 %194 to i8
  %198 = call i8 @llvm.ctpop.i8(i8 %197)
  %199 = and i8 %198, 1
  %200 = icmp eq i8 %199, 0
  store i1 %200, i1* @pf
  store i64 %194, i64* @rsi

; 0x200000111a
  store volatile i64 137438957850, i64* @_asm_program_counter
  %201 = load i64, i64* @rsi
  store i64 %201, i64* @rax

; 0x200000111d
  store volatile i64 137438957853, i64* @_asm_program_counter
  ret i64 undef

dec_label_pc_200000111e:                          ; preds = %dec_label_pc_20000010a0

; 0x200000111e
  store volatile i64 137438957854, i64* @_asm_program_counter
  %202 = load i64, i64* @rsi
  store i64 %202, i64* @rax

; 0x2000001121
  store volatile i64 137438957857, i64* @_asm_program_counter
  %203 = load i64, i64* @rax
  %204 = load i1, i1* @of
  %205 = lshr i64 %203, 3
  %206 = icmp eq i64 %205, 0
  store i1 %206, i1* @zf
  %207 = icmp slt i64 %205, 0
  store i1 %207, i1* @sf
  %208 = trunc i64 %205 to i8
  %209 = call i8 @llvm.ctpop.i8(i8 %208)
  %210 = and i8 %209, 1
  %211 = icmp eq i8 %210, 0
  store i1 %211, i1* @pf
  store i64 %205, i64* @rax
  %212 = and i64 4, %203
  %213 = icmp ne i64 %212, 0
  store i1 %213, i1* @cf
  %214 = icmp slt i64 %203, 0
  %215 = select i1 false, i1 %214, i1 %204
  store i1 %215, i1* @of

; 0x2000001125
  store volatile i64 137438957861, i64* @_asm_program_counter
  store i64 2361183241434822607, i64* @rcx

; 0x200000112f
  store volatile i64 137438957871, i64* @_asm_program_counter
  %216 = load i64, i64* @rcx
  %217 = load i64, i64* @rax
  %218 = zext i64 %216 to i128
  %219 = zext i64 %217 to i128
  %220 = mul i128 %218, %219
  %221 = trunc i128 %220 to i64
  %222 = lshr i128 %220, 64
  %223 = trunc i128 %222 to i64
  %224 = icmp ne i64 %223, 0
  store i64 %221, i64* @rax
  store i64 %223, i64* @rdx
  store i1 %224, i1* @of
  store i1 %224, i1* @cf

; 0x2000001132
  store volatile i64 137438957874, i64* @_asm_program_counter
  %225 = load i64, i64* @rdx
  %226 = load i1, i1* @of
  %227 = lshr i64 %225, 4
  %228 = icmp eq i64 %227, 0
  store i1 %228, i1* @zf
  %229 = icmp slt i64 %227, 0
  store i1 %229, i1* @sf
  %230 = trunc i64 %227 to i8
  %231 = call i8 @llvm.ctpop.i8(i8 %230)
  %232 = and i8 %231, 1
  %233 = icmp eq i8 %232, 0
  store i1 %233, i1* @pf
  store i64 %227, i64* @rdx
  %234 = and i64 8, %225
  %235 = icmp ne i64 %234, 0
  store i1 %235, i1* @cf
  %236 = icmp slt i64 %225, 0
  %237 = select i1 false, i1 %236, i1 %226
  store i1 %237, i1* @of

; 0x2000001136
  store volatile i64 137438957878, i64* @_asm_program_counter
  %238 = load i64, i64* @rax
  %239 = load i64, i64* @rdx
  %240 = sext i64 %239 to i128
  %241 = mul i128 %240, 1000
  %242 = trunc i128 %241 to i64
  store i64 %242, i64* @rax
  %243 = trunc i128 %241 to i64
  %244 = sext i64 %243 to i128
  %245 = icmp ne i128 %241, %244
  store i1 %245, i1* @of
  store i1 %245, i1* @cf

; 0x200000113d
  store volatile i64 137438957885, i64* @_asm_program_counter
  %246 = load i64, i64* @rsi
  %247 = load i64, i64* @rax
  %248 = sub i64 %246, %247
  %249 = and i64 %246, 15
  %250 = and i64 %247, 15
  %251 = sub i64 %249, %250
  %252 = icmp ugt i64 %251, 15
  %253 = icmp ult i64 %246, %247
  %254 = xor i64 %246, %247
  %255 = xor i64 %246, %248
  %256 = and i64 %254, %255
  %257 = icmp slt i64 %256, 0
  store i1 %252, i1* @az
  store i1 %253, i1* @cf
  store i1 %257, i1* @of
  %258 = icmp eq i64 %248, 0
  store i1 %258, i1* @zf
  %259 = icmp slt i64 %248, 0
  store i1 %259, i1* @sf
  %260 = trunc i64 %248 to i8
  %261 = call i8 @llvm.ctpop.i8(i8 %260)
  %262 = and i8 %261, 1
  %263 = icmp eq i8 %262, 0
  store i1 %263, i1* @pf
  store i64 %248, i64* @rsi

; 0x2000001140
  store volatile i64 137438957888, i64* @_asm_program_counter
  %264 = load i64, i64* @rsi
  store i64 %264, i64* @rax

; 0x2000001143
  store volatile i64 137438957891, i64* @_asm_program_counter
  ret i64 undef
}

define i64 @function_2000001150() {
dec_label_pc_2000001150:

; 0x2000001150
  store volatile i64 137438957904, i64* @_asm_program_counter
  %0 = load i64, i64* @rax
  %1 = load i64, i64* @rsp
  %2 = sub i64 %1, 8
  %3 = inttoptr i64 %2 to i64*
  store i64 %0, i64* %3
  store i64 %2, i64* @rsp

; 0x2000001151
  store volatile i64 137438957905, i64* @_asm_program_counter
  %4 = load i64, i64* @rdi
  store i64 %4, i64* @rax

; 0x2000001154
  store volatile i64 137438957908, i64* @_asm_program_counter
  %5 = load i64, i64* @rax
  %6 = trunc i64 %5 to i32
  %7 = zext i32 %6 to i64
  store i64 %7, i64* @rcx

; 0x2000001156
  store volatile i64 137438957910, i64* @_asm_program_counter
  %8 = load i64, i64* @rcx
  %9 = trunc i64 %8 to i32
  %10 = and i32 %9, 3
  store i1 false, i1* @az
  store i1 false, i1* @cf
  store i1 false, i1* @of
  %11 = icmp eq i32 %10, 0
  store i1 %11, i1* @zf
  %12 = icmp slt i32 %10, 0
  store i1 %12, i1* @sf
  %13 = trunc i32 %10 to i8
  %14 = call i8 @llvm.ctpop.i8(i8 %13)
  %15 = and i8 %14, 1
  %16 = icmp eq i8 %15, 0
  store i1 %16, i1* @pf
  %17 = zext i32 %10 to i64
  store i64 %17, i64* @rcx

; 0x2000001159
  store volatile i64 137438957913, i64* @_asm_program_counter
  store i64 137438961664, i64* @rdx

; 0x2000001160
  store volatile i64 137438957920, i64* @_asm_program_counter
  %18 = load i64, i64* @rdx
  %19 = load i64, i64* @rcx
  %20 = mul i64 %19, 8
  %21 = add i64 %18, %20
  %22 = inttoptr i64 %21 to i64*
  %23 = load i64, i64* %22
  store i64 %23, i64* @rcx

; 0x2000001164
  store volatile i64 137438957924, i64* @_asm_program_counter
  %24 = load i64, i64* @rsi
  store i64 %24, i64* @rdi

; 0x2000001167
  store volatile i64 137438957927, i64* @_asm_program_counter
  %25 = load i64, i64* @rax
  store i64 %25, i64* @rsi

; 0x200000116a
  store volatile i64 137438957930, i64* @_asm_program_counter

; 0x200000116c
  store volatile i64 137438957932, i64* @_asm_program_counter
  %26 = load i64, i64* @rax
  %27 = add i64 %26, 1
  %28 = and i64 %26, 15
  %29 = add i64 %28, 1
  %30 = icmp ugt i64 %29, 15
  %31 = xor i64 %26, %27
  %32 = xor i64 1, %27
  %33 = and i64 %31, %32
  %34 = icmp slt i64 %33, 0
  store i1 %30, i1* @az
  store i1 %34, i1* @of
  %35 = icmp eq i64 %27, 0
  store i1 %35, i1* @zf
  %36 = icmp slt i64 %27, 0
  store i1 %36, i1* @sf
  %37 = trunc i64 %27 to i8
  %38 = call i8 @llvm.ctpop.i8(i8 %37)
  %39 = and i8 %38, 1
  %40 = icmp eq i8 %39, 0
  store i1 %40, i1* @pf
  store i64 %27, i64* @rax

; 0x200000116f
  store volatile i64 137438957935, i64* @_asm_program_counter
  %41 = load i64, i64* @rsp
  %42 = inttoptr i64 %41 to i64*
  %43 = load i64, i64* %42
  store i64 %43, i64* @rcx
  %44 = add i64 %41, 8
  store i64 %44, i64* @rsp

; 0x2000001170
  store volatile i64 137438957936, i64* @_asm_program_counter
  ret i64 undef
}

define i64 @function_2000001180() {
dec_label_pc_2000001180:

; 0x2000001180
  store volatile i64 137438957952, i64* @_asm_program_counter
  %0 = load i64, i64* @rsi
  %1 = trunc i64 %0 to i32
  %2 = zext i32 %1 to i64
  store i64 %2, i64* @rax

; 0x2000001182
  store volatile i64 137438957954, i64* @_asm_program_counter
  %3 = load i64, i64* @rax
  %4 = trunc i64 %3 to i32
  %5 = and i32 %4, 3
  store i1 false, i1* @az
  store i1 false, i1* @cf
  store i1 false, i1* @of
  %6 = icmp eq i32 %5, 0
  store i1 %6, i1* @zf
  %7 = icmp slt i32 %5, 0
  store i1 %7, i1* @sf
  %8 = trunc i32 %5 to i8
  %9 = call i8 @llvm.ctpop.i8(i8 %8)
  %10 = and i8 %9, 1
  %11 = icmp eq i8 %10, 0
  store i1 %11, i1* @pf
  %12 = zext i32 %5 to i64
  store i64 %12, i64* @rax

; 0x2000001185
  store volatile i64 137438957957, i64* @_asm_program_counter
  store i64 137438961664, i64* @rcx

; 0x200000118c
  store volatile i64 137438957964, i64* @_asm_program_counter
  %13 = load i64, i64* @rcx
  %14 = load i64, i64* @rax
  %15 = mul i64 %14, 8
  %16 = add i64 %13, %15
  %17 = inttoptr i64 %16 to i64*
  %18 = load i64, i64* %17
  store i64 %18, i64* @rax

; 0x2000001190
  store volatile i64 137438957968, i64* @_asm_program_counter
  ret i64 undef
}

define i64 @function_20000011a0() {
dec_label_pc_20000011a0:

; 0x20000011a0
  store volatile i64 137438957984, i64* @_asm_program_counter
  %0 = load i64, i64* @rax
  %1 = load i64, i64* @rsp
  %2 = sub i64 %1, 8
  %3 = inttoptr i64 %2 to i64*
  store i64 %0, i64* %3
  store i64 %2, i64* @rsp

; 0x20000011a1
  store volatile i64 137438957985, i64* @_asm_program_counter
  %4 = load i64, i64* @rsi
  store i64 %4, i64* @rdx

; 0x20000011a4
  store volatile i64 137438957988, i64* @_asm_program_counter
  %5 = load i64, i64* @rdx
  %6 = load i64, i64* @rdi
  %7 = xor i64 %5, %6
  store i1 false, i1* @az
  store i1 false, i1* @cf
  store i1 false, i1* @of
  %8 = icmp eq i64 %7, 0
  store i1 %8, i1* @zf
  %9 = icmp slt i64 %7, 0
  store i1 %9, i1* @sf
  %10 = trunc i64 %7 to i8
  %11 = call i8 @llvm.ctpop.i8(i8 %10)
  %12 = and i8 %11, 1
  %13 = icmp eq i8 %12, 0
  store i1 %13, i1* @pf
  store i64 %7, i64* @rdx

; 0x20000011a7
  store volatile i64 137438957991, i64* @_asm_program_counter
  %14 = load i64, i64* @rdi
  %15 = add i64 %14, 1
  store i64 %15, i64* @rcx

; 0x20000011ab
  store volatile i64 137438957995, i64* @_asm_program_counter
  %16 = load i64, i64* @rsi
  %17 = add i64 %16, 2
  store i64 %17, i64* @r8

; 0x20000011af
  store volatile i64 137438957999, i64* @_asm_program_counter
  %18 = load i64, i64* @rsi
  store i64 %18, i64* @r9

; 0x20000011b2
  store volatile i64 137438958002, i64* @_asm_program_counter
  %19 = load i64, i64* @r9
  %20 = load i64, i64* @rdi
  %21 = sext i64 %19 to i128
  %22 = sext i64 %20 to i128
  %23 = mul i128 %21, %22
  %24 = trunc i128 %23 to i64
  store i64 %24, i64* @r9
  %25 = trunc i128 %23 to i64
  %26 = sext i64 %25 to i128
  %27 = icmp ne i128 %23, %26
  store i1 %27, i1* @of
  store i1 %27, i1* @cf

; 0x20000011b6
  store volatile i64 137438958006, i64* @_asm_program_counter
  %28 = load i64, i64* @rdi
  store i64 %28, i64* @rax

; 0x20000011b9
  store volatile i64 137438958009, i64* @_asm_program_counter
  %29 = load i64, i64* @rax
  %30 = load i64, i64* @rsi
  %31 = sub i64 %29, %30
  %32 = and i64 %29, 15
  %33 = and i64 %30, 15
  %34 = sub i64 %32, %33
  %35 = icmp ugt i64 %34, 15
  %36 = icmp ult i64 %29, %30
  %37 = xor i64 %29, %30
  %38 = xor i64 %29, %31
  %39 = and i64 %37, %38
  %40 = icmp slt i64 %39, 0
  store i1 %35, i1* @az
  store i1 %36, i1* @cf
  store i1 %40, i1* @of
  %41 = icmp eq i64 %31, 0
  store i1 %41, i1* @zf
  %42 = icmp slt i64 %31, 0
  store i1 %42, i1* @sf
  %43 = trunc i64 %31 to i8
  %44 = call i8 @llvm.ctpop.i8(i8 %43)
  %45 = and i8 %44, 1
  %46 = icmp eq i8 %45, 0
  store i1 %46, i1* @pf
  store i64 %31, i64* @rax

; 0x20000011bc
  store volatile i64 137438958012, i64* @_asm_program_counter
  %47 = load i64, i64* @rsi
  store i64 %47, i64* @r10

; 0x20000011bf
  store volatile i64 137438958015, i64* @_asm_program_counter
  %48 = load i64, i64* @r10
  %49 = load i1, i1* @of
  %50 = lshr i64 %48, 1
  %51 = icmp eq i64 %50, 0
  store i1 %51, i1* @zf
  %52 = icmp slt i64 %50, 0
  store i1 %52, i1* @sf
  %53 = trunc i64 %50 to i8
  %54 = call i8 @llvm.ctpop.i8(i8 %53)
  %55 = and i8 %54, 1
  %56 = icmp eq i8 %55, 0
  store i1 %56, i1* @pf
  store i64 %50, i64* @r10
  %57 = and i64 1, %48
  %58 = icmp ne i64 %57, 0
  store i1 %58, i1* @cf
  %59 = icmp slt i64 %48, 0
  %60 = select i1 true, i1 %59, i1 %49
  store i1 %60, i1* @of

; 0x20000011c2
  store volatile i64 137438958018, i64* @_asm_program_counter
  %61 = load i64, i64* @r10
  %62 = load i64, i64* @rsp
  %63 = sub i64 %62, 8
  %64 = inttoptr i64 %63 to i64*
  store i64 %61, i64* %64
  store i64 %63, i64* @rsp

; 0x20000011c4
  store volatile i64 137438958020, i64* @_asm_program_counter
  %65 = load i64, i64* @rax
  %66 = load i64, i64* @rsp
  %67 = sub i64 %66, 8
  %68 = inttoptr i64 %67 to i64*
  store i64 %65, i64* %68
  store i64 %67, i64* @rsp

; 0x20000011c5
  store volatile i64 137438958021, i64* @_asm_program_counter
  %69 = call i64 @function_20000011d0()
  store i64 %69, i64* @rax

; 0x20000011ca
  store volatile i64 137438958026, i64* @_asm_program_counter
  %70 = load i64, i64* @rsp
  %71 = add i64 %70, 16
  %72 = and i64 %70, 15
  %73 = add i64 %72, 0
  %74 = icmp ugt i64 %73, 15
  %75 = icmp ult i64 %71, %70
  %76 = xor i64 %70, %71
  %77 = xor i64 16, %71
  %78 = and i64 %76, %77
  %79 = icmp slt i64 %78, 0
  store i1 %74, i1* @az
  store i1 %75, i1* @cf
  store i1 %79, i1* @of
  %80 = icmp eq i64 %71, 0
  store i1 %80, i1* @zf
  %81 = icmp slt i64 %71, 0
  store i1 %81, i1* @sf
  %82 = trunc i64 %71 to i8
  %83 = call i8 @llvm.ctpop.i8(i8 %82)
  %84 = and i8 %83, 1
  %85 = icmp eq i8 %84, 0
  store i1 %85, i1* @pf
  store i64 %71, i64* @rsp

; 0x20000011ce
  store volatile i64 137438958030, i64* @_asm_program_counter
  %86 = load i64, i64* @rsp
  %87 = inttoptr i64 %86 to i64*
  %88 = load i64, i64* %87
  store i64 %88, i64* @rcx
  %89 = add i64 %86, 8
  store i64 %89, i64* @rsp

; 0x20000011cf
  store volatile i64 137438958031, i64* @_asm_program_counter
  ret i64 undef
}

define i64 @function_20000011d0() {
dec_label_pc_20000011d0:

; 0x20000011d0
  store volatile i64 137438958032, i64* @_asm_program_counter
  %0 = load i64, i64* @rsp
  %1 = add i64 %0, 16
  %2 = inttoptr i64 %1 to i64*
  %3 = load i64, i64* %2
  store i64 %3, i64* @rax

; 0x20000011d5
  store volatile i64 137438958037, i64* @_asm_program_counter
  %4 = load i64, i64* @rsp
  %5 = add i64 %4, 8
  %6 = inttoptr i64 %5 to i64*
  %7 = load i64, i64* %6
  store i64 %7, i64* @r10

; 0x20000011da
  store volatile i64 137438958042, i64* @_asm_program_counter
  %8 = load i64, i64* @rdi
  %9 = load i64, i64* @rsi
  %10 = mul i64 %9, 2
  %11 = add i64 %8, %10
  store i64 %11, i64* @rsi

; 0x20000011de
  store volatile i64 137438958046, i64* @_asm_program_counter
  %12 = load i64, i64* @rdx
  %13 = load i64, i64* @rdx
  %14 = mul i64 %13, 2
  %15 = add i64 %12, %14
  store i64 %15, i64* @rdx

; 0x20000011e2
  store volatile i64 137438958050, i64* @_asm_program_counter
  %16 = load i64, i64* @rdx
  %17 = load i64, i64* @rsi
  %18 = add i64 %16, %17
  %19 = and i64 %16, 15
  %20 = and i64 %17, 15
  %21 = add i64 %19, %20
  %22 = icmp ugt i64 %21, 15
  %23 = icmp ult i64 %18, %16
  %24 = xor i64 %16, %18
  %25 = xor i64 %17, %18
  %26 = and i64 %24, %25
  %27 = icmp slt i64 %26, 0
  store i1 %22, i1* @az
  store i1 %23, i1* @cf
  store i1 %27, i1* @of
  %28 = icmp eq i64 %18, 0
  store i1 %28, i1* @zf
  %29 = icmp slt i64 %18, 0
  store i1 %29, i1* @sf
  %30 = trunc i64 %18 to i8
  %31 = call i8 @llvm.ctpop.i8(i8 %30)
  %32 = and i8 %31, 1
  %33 = icmp eq i8 %32, 0
  store i1 %33, i1* @pf
  store i64 %18, i64* @rdx

; 0x20000011e5
  store volatile i64 137438958053, i64* @_asm_program_counter
  %34 = load i64, i64* @rdx
  %35 = load i64, i64* @rcx
  %36 = mul i64 %35, 4
  %37 = add i64 %34, %36
  store i64 %37, i64* @rcx

; 0x20000011e9
  store volatile i64 137438958057, i64* @_asm_program_counter
  %38 = load i64, i64* @r8
  %39 = load i64, i64* @r8
  %40 = mul i64 %39, 4
  %41 = add i64 %38, %40
  store i64 %41, i64* @rdx

; 0x20000011ed
  store volatile i64 137438958061, i64* @_asm_program_counter
  %42 = load i64, i64* @rdx
  %43 = load i64, i64* @rcx
  %44 = add i64 %42, %43
  %45 = and i64 %42, 15
  %46 = and i64 %43, 15
  %47 = add i64 %45, %46
  %48 = icmp ugt i64 %47, 15
  %49 = icmp ult i64 %44, %42
  %50 = xor i64 %42, %44
  %51 = xor i64 %43, %44
  %52 = and i64 %50, %51
  %53 = icmp slt i64 %52, 0
  store i1 %48, i1* @az
  store i1 %49, i1* @cf
  store i1 %53, i1* @of
  %54 = icmp eq i64 %44, 0
  store i1 %54, i1* @zf
  %55 = icmp slt i64 %44, 0
  store i1 %55, i1* @sf
  %56 = trunc i64 %44 to i8
  %57 = call i8 @llvm.ctpop.i8(i8 %56)
  %58 = and i8 %57, 1
  %59 = icmp eq i8 %58, 0
  store i1 %59, i1* @pf
  store i64 %44, i64* @rdx

; 0x20000011f0
  store volatile i64 137438958064, i64* @_asm_program_counter
  %60 = load i64, i64* @r9
  %61 = load i64, i64* @r9
  %62 = mul i64 %61, 2
  %63 = add i64 %60, %62
  store i64 %63, i64* @rcx

; 0x20000011f4
  store volatile i64 137438958068, i64* @_asm_program_counter
  %64 = load i64, i64* @rdx
  %65 = load i64, i64* @rcx
  %66 = mul i64 %65, 2
  %67 = add i64 %64, %66
  store i64 %67, i64* @rcx

; 0x20000011f8
  store volatile i64 137438958072, i64* @_asm_program_counter
  %68 = load i64, i64* @rcx
  %69 = load i64, i64* @r10
  %70 = mul i64 %69, 8
  %71 = add i64 %68, %70
  store i64 %71, i64* @rcx

; 0x20000011fc
  store volatile i64 137438958076, i64* @_asm_program_counter
  %72 = load i64, i64* @rcx
  %73 = load i64, i64* @r10
  %74 = sub i64 %72, %73
  %75 = and i64 %72, 15
  %76 = and i64 %73, 15
  %77 = sub i64 %75, %76
  %78 = icmp ugt i64 %77, 15
  %79 = icmp ult i64 %72, %73
  %80 = xor i64 %72, %73
  %81 = xor i64 %72, %74
  %82 = and i64 %80, %81
  %83 = icmp slt i64 %82, 0
  store i1 %78, i1* @az
  store i1 %79, i1* @cf
  store i1 %83, i1* @of
  %84 = icmp eq i64 %74, 0
  store i1 %84, i1* @zf
  %85 = icmp slt i64 %74, 0
  store i1 %85, i1* @sf
  %86 = trunc i64 %74 to i8
  %87 = call i8 @llvm.ctpop.i8(i8 %86)
  %88 = and i8 %87, 1
  %89 = icmp eq i8 %88, 0
  store i1 %89, i1* @pf
  store i64 %74, i64* @rcx

; 0x20000011ff
  store volatile i64 137438958079, i64* @_asm_program_counter
  %90 = load i64, i64* @rcx
  %91 = load i64, i64* @rax
  %92 = mul i64 %91, 8
  %93 = add i64 %90, %92
  store i64 %93, i64* @rax

; 0x2000001203
  store volatile i64 137438958083, i64* @_asm_program_counter
  ret i64 undef
}

define i64 @function_2000001210() {
dec_label_pc_2000001210:

; 0x2000001210
  store volatile i64 137438958096, i64* @_asm_program_counter
  %0 = load i64, i64* @rax
  %1 = load i64, i64* @rsp
  %2 = sub i64 %1, 8
  %3 = inttoptr i64 %2 to i64*
  store i64 %0, i64* %3
  store i64 %2, i64* @rsp

; 0x2000001211
  store volatile i64 137438958097, i64* @_asm_program_counter
  %4 = load i64, i64* @rdi
  store i64 %4, i64* @rax

; 0x2000001214
  store volatile i64 137438958100, i64* @_asm_program_counter
  %5 = load i64, i64* @rsi
  %6 = load i64, i64* @rdi
  %7 = mul i64 %6, 1
  %8 = add i64 %5, %7
  store i64 %8, i64* @r10

; 0x2000001218
  store volatile i64 137438958104, i64* @_asm_program_counter
  %9 = load i64, i64* @rsi
  store i64 %9, i64* @r11

; 0x200000121b
  store volatile i64 137438958107, i64* @_asm_program_counter
  %10 = load i64, i64* @r11
  %11 = load i64, i64* @rdi
  %12 = xor i64 %10, %11
  store i1 false, i1* @az
  store i1 false, i1* @cf
  store i1 false, i1* @of
  %13 = icmp eq i64 %12, 0
  store i1 %13, i1* @zf
  %14 = icmp slt i64 %12, 0
  store i1 %14, i1* @sf
  %15 = trunc i64 %12 to i8
  %16 = call i8 @llvm.ctpop.i8(i8 %15)
  %17 = and i8 %16, 1
  %18 = icmp eq i8 %17, 0
  store i1 %18, i1* @pf
  store i64 %12, i64* @r11

; 0x200000121e
  store volatile i64 137438958110, i64* @_asm_program_counter
  store i64 3, i64* @rdx

; 0x2000001223
  store volatile i64 137438958115, i64* @_asm_program_counter
  store i64 4, i64* @rcx

; 0x2000001228
  store volatile i64 137438958120, i64* @_asm_program_counter
  store i64 5, i64* @r8

; 0x200000122e
  store volatile i64 137438958126, i64* @_asm_program_counter
  store i64 6, i64* @r9

; 0x2000001234
  store volatile i64 137438958132, i64* @_asm_program_counter
  %19 = load i64, i64* @rsi
  store i64 %19, i64* @rdi

; 0x2000001237
  store volatile i64 137438958135, i64* @_asm_program_counter
  %20 = load i64, i64* @rax
  store i64 %20, i64* @rsi

; 0x200000123a
  store volatile i64 137438958138, i64* @_asm_program_counter
  %21 = load i64, i64* @r11
  %22 = load i64, i64* @rsp
  %23 = sub i64 %22, 8
  %24 = inttoptr i64 %23 to i64*
  store i64 %21, i64* %24
  store i64 %23, i64* @rsp

; 0x200000123c
  store volatile i64 137438958140, i64* @_asm_program_counter
  %25 = load i64, i64* @r10
  %26 = load i64, i64* @rsp
  %27 = sub i64 %26, 8
  %28 = inttoptr i64 %27 to i64*
  store i64 %25, i64* %28
  store i64 %27, i64* @rsp

; 0x200000123e
  store volatile i64 137438958142, i64* @_asm_program_counter
  %29 = call i64 @function_2000001000()
  store i64 %29, i64* @rax

; 0x2000001243
  store volatile i64 137438958147, i64* @_asm_program_counter
  %30 = load i64, i64* @rsp
  %31 = add i64 %30, 16
  %32 = and i64 %30, 15
  %33 = add i64 %32, 0
  %34 = icmp ugt i64 %33, 15
  %35 = icmp ult i64 %31, %30
  %36 = xor i64 %30, %31
  %37 = xor i64 16, %31
  %38 = and i64 %36, %37
  %39 = icmp slt i64 %38, 0
  store i1 %34, i1* @az
  store i1 %35, i1* @cf
  store i1 %39, i1* @of
  %40 = icmp eq i64 %31, 0
  store i1 %40, i1* @zf
  %41 = icmp slt i64 %31, 0
  store i1 %41, i1* @sf
  %42 = trunc i64 %31 to i8
  %43 = call i8 @llvm.ctpop.i8(i8 %42)
  %44 = and i8 %43, 1
  %45 = icmp eq i8 %44, 0
  store i1 %45, i1* @pf
  store i64 %31, i64* @rsp

; 0x2000001247
  store volatile i64 137438958151, i64* @_asm_program_counter
  %46 = load i64, i64* @rax
  %47 = add i64 %46, 1
  %48 = and i64 %46, 15
  %49 = add i64 %48, 1
  %50 = icmp ugt i64 %49, 15
  %51 = xor i64 %46, %47
  %52 = xor i64 1, %47
  %53 = and i64 %51, %52
  %54 = icmp slt i64 %53, 0
  store i1 %50, i1* @az
  store i1 %54, i1* @of
  %55 = icmp eq i64 %47, 0
  store i1 %55, i1* @zf
  %56 = icmp slt i64 %47, 0
  store i1 %56, i1* @sf
  %57 = trunc i64 %47 to i8
  %58 = call i8 @llvm.ctpop.i8(i8 %57)
  %59 = and i8 %58, 1
  %60 = icmp eq i8 %59, 0
  store i1 %60, i1* @pf
  store i64 %47, i64* @rax

; 0x200000124a
  store volatile i64 137438958154, i64* @_asm_program_counter
  %61 = load i64, i64* @rsp
  %62 = inttoptr i64 %61 to i64*
  %63 = load i64, i64* %62
  store i64 %63, i64* @rcx
  %64 = add i64 %61, 8
  store i64 %64, i64* @rsp

; 0x200000124b
  store volatile i64 137438958155, i64* @_asm_program_counter
  ret i64 undef
}

define i64 @function_2000001250() {
dec_label_pc_2000001250:

; 0x2000001250
  store volatile i64 137438958160, i64* @_asm_program_counter
  %0 = load i64, i64* @r15
  %1 = load i64, i64* @rsp
  %2 = sub i64 %1, 8
  %3 = inttoptr i64 %2 to i64*
  store i64 %0, i64* %3
  store i64 %2, i64* @rsp

; 0x2000001252
  store volatile i64 137438958162, i64* @_asm_program_counter
  %4 = load i64, i64* @r14
  %5 = load i64, i64* @rsp
  %6 = sub i64 %5, 8
  %7 = inttoptr i64 %6 to i64*
  store i64 %4, i64* %7
  store i64 %6, i64* @rsp

; 0x2000001254
  store volatile i64 137438958164, i64* @_asm_program_counter
  %8 = load i64, i64* @r12
  %9 = load i64, i64* @rsp
  %10 = sub i64 %9, 8
  %11 = inttoptr i64 %10 to i64*
  store i64 %8, i64* %11
  store i64 %10, i64* @rsp

; 0x2000001256
  store volatile i64 137438958166, i64* @_asm_program_counter
  %12 = load i64, i64* @rbx
  %13 = load i64, i64* @rsp
  %14 = sub i64 %13, 8
  %15 = inttoptr i64 %14 to i64*
  store i64 %12, i64* %15
  store i64 %14, i64* @rsp

; 0x2000001257
  store volatile i64 137438958167, i64* @_asm_program_counter
  %16 = load i64, i64* @rax
  %17 = load i64, i64* @rsp
  %18 = sub i64 %17, 8
  %19 = inttoptr i64 %18 to i64*
  store i64 %16, i64* %19
  store i64 %18, i64* @rsp

; 0x2000001258
  store volatile i64 137438958168, i64* @_asm_program_counter
  %20 = load i64, i64* @rsi
  store i64 %20, i64* @rbx

; 0x200000125b
  store volatile i64 137438958171, i64* @_asm_program_counter
  %21 = load i64, i64* @rdi
  store i64 %21, i64* @r14

; 0x200000125e
  store volatile i64 137438958174, i64* @_asm_program_counter
  store i64 -2049638230412172401, i64* @r15

; 0x2000001268
  store volatile i64 137438958184, i64* @_asm_program_counter
  %22 = load i64, i64* @rdi
  store i64 %22, i64* @rax

; 0x200000126b
  store volatile i64 137438958187, i64* @_asm_program_counter
  %23 = load i64, i64* @r15
  %24 = load i64, i64* @rax
  %25 = zext i64 %23 to i128
  %26 = zext i64 %24 to i128
  %27 = mul i128 %25, %26
  %28 = trunc i128 %27 to i64
  %29 = lshr i128 %27, 64
  %30 = trunc i128 %29 to i64
  %31 = icmp ne i64 %30, 0
  store i64 %28, i64* @rax
  store i64 %30, i64* @rdx
  store i1 %31, i1* @of
  store i1 %31, i1* @cf

; 0x200000126e
  store volatile i64 137438958190, i64* @_asm_program_counter
  %32 = load i64, i64* @rdx
  %33 = load i1, i1* @of
  %34 = lshr i64 %32, 3
  %35 = icmp eq i64 %34, 0
  store i1 %35, i1* @zf
  %36 = icmp slt i64 %34, 0
  store i1 %36, i1* @sf
  %37 = trunc i64 %34 to i8
  %38 = call i8 @llvm.ctpop.i8(i8 %37)
  %39 = and i8 %38, 1
  %40 = icmp eq i8 %39, 0
  store i1 %40, i1* @pf
  store i64 %34, i64* @rdx
  %41 = and i64 4, %32
  %42 = icmp ne i64 %41, 0
  store i1 %42, i1* @cf
  %43 = icmp slt i64 %32, 0
  %44 = select i1 false, i1 %43, i1 %33
  store i1 %44, i1* @of

; 0x2000001272
  store volatile i64 137438958194, i64* @_asm_program_counter
  %45 = load i64, i64* @rdx
  %46 = and i64 %45, -2
  store i1 false, i1* @az
  store i1 false, i1* @cf
  store i1 false, i1* @of
  %47 = icmp eq i64 %46, 0
  store i1 %47, i1* @zf
  %48 = icmp slt i64 %46, 0
  store i1 %48, i1* @sf
  %49 = trunc i64 %46 to i8
  %50 = call i8 @llvm.ctpop.i8(i8 %49)
  %51 = and i8 %50, 1
  %52 = icmp eq i8 %51, 0
  store i1 %52, i1* @pf
  store i64 %46, i64* @rdx

; 0x2000001276
  store volatile i64 137438958198, i64* @_asm_program_counter
  %53 = load i64, i64* @rdx
  %54 = load i64, i64* @rdx
  %55 = mul i64 %54, 8
  %56 = add i64 %53, %55
  store i64 %56, i64* @rax

; 0x200000127a
  store volatile i64 137438958202, i64* @_asm_program_counter
  %57 = load i64, i64* @r14
  %58 = load i64, i64* @rax
  %59 = sub i64 %57, %58
  %60 = and i64 %57, 15
  %61 = and i64 %58, 15
  %62 = sub i64 %60, %61
  %63 = icmp ugt i64 %62, 15
  %64 = icmp ult i64 %57, %58
  %65 = xor i64 %57, %58
  %66 = xor i64 %57, %59
  %67 = and i64 %65, %66
  %68 = icmp slt i64 %67, 0
  store i1 %63, i1* @az
  store i1 %64, i1* @cf
  store i1 %68, i1* @of
  %69 = icmp eq i64 %59, 0
  store i1 %69, i1* @zf
  %70 = icmp slt i64 %59, 0
  store i1 %70, i1* @sf
  %71 = trunc i64 %59 to i8
  %72 = call i8 @llvm.ctpop.i8(i8 %71)
  %73 = and i8 %72, 1
  %74 = icmp eq i8 %73, 0
  store i1 %74, i1* @pf
  store i64 %59, i64* @r14

; 0x200000127d
  store volatile i64 137438958205, i64* @_asm_program_counter
  %75 = load i64, i64* @r12
  %76 = trunc i64 %75 to i32
  %77 = load i64, i64* @r12
  %78 = trunc i64 %77 to i32
  %79 = xor i32 %76, %78
  store i1 false, i1* @az
  store i1 false, i1* @cf
  store i1 false, i1* @of
  %80 = icmp eq i32 %79, 0
  store i1 %80, i1* @zf
  %81 = icmp slt i32 %79, 0
  store i1 %81, i1* @sf
  %82 = trunc i32 %79 to i8
  %83 = call i8 @llvm.ctpop.i8(i8 %82)
  %84 = and i8 %83, 1
  %85 = icmp eq i8 %84, 0
  store i1 %85, i1* @pf
  %86 = zext i32 %79 to i64
  store i64 %86, i64* @r12

; 0x2000001280
  store volatile i64 137438958208, i64* @_asm_program_counter
  %87 = load i64, i64* @r14
  %88 = sub i64 %87, 2
  %89 = and i64 %87, 15
  %90 = sub i64 %89, 2
  %91 = icmp ugt i64 %90, 15
  %92 = icmp ult i64 %87, 2
  %93 = xor i64 %87, 2
  %94 = xor i64 %87, %88
  %95 = and i64 %93, %94
  %96 = icmp slt i64 %95, 0
  store i1 %91, i1* @az
  store i1 %92, i1* @cf
  store i1 %96, i1* @of
  %97 = icmp eq i64 %88, 0
  store i1 %97, i1* @zf
  %98 = icmp slt i64 %88, 0
  store i1 %98, i1* @sf
  %99 = trunc i64 %88 to i8
  %100 = call i8 @llvm.ctpop.i8(i8 %99)
  %101 = and i8 %100, 1
  %102 = icmp eq i8 %101, 0
  store i1 %102, i1* @pf

; 0x2000001284
  store volatile i64 137438958212, i64* @_asm_program_counter
  %103 = load i1, i1* @cf
  br i1 %103, label %dec_label_pc_20000012c5, label %dec_label_pc_2000001286

dec_label_pc_2000001286:                          ; preds = %dec_label_pc_2000001250

; 0x2000001286
  store volatile i64 137438958214, i64* @_asm_program_counter
  br label %dec_label_pc_2000001290

dec_label_pc_2000001290:                          ; preds = %dec_label_pc_2000001290, %dec_label_pc_2000001286

; 0x2000001290
  store volatile i64 137438958224, i64* @_asm_program_counter
  %104 = load i64, i64* @r14
  %105 = add i64 %104, -1
  store i64 %105, i64* @rdi

; 0x2000001294
  store volatile i64 137438958228, i64* @_asm_program_counter
  %106 = load i64, i64* @rbx
  store i64 %106, i64* @rsi

; 0x2000001297
  store volatile i64 137438958231, i64* @_asm_program_counter
  %107 = call i64 @function_2000001450()
  store i64 %107, i64* @rax

; 0x200000129c
  store volatile i64 137438958236, i64* @_asm_program_counter
  %108 = load i64, i64* @rax
  store i64 %108, i64* @rcx

; 0x200000129f
  store volatile i64 137438958239, i64* @_asm_program_counter
  %109 = load i64, i64* @r14
  %110 = add i64 %109, -2
  store i64 %110, i64* @rax

; 0x20000012a3
  store volatile i64 137438958243, i64* @_asm_program_counter
  %111 = load i64, i64* @r15
  %112 = load i64, i64* @rax
  %113 = zext i64 %111 to i128
  %114 = zext i64 %112 to i128
  %115 = mul i128 %113, %114
  %116 = trunc i128 %115 to i64
  %117 = lshr i128 %115, 64
  %118 = trunc i128 %117 to i64
  %119 = icmp ne i64 %118, 0
  store i64 %116, i64* @rax
  store i64 %118, i64* @rdx
  store i1 %119, i1* @of
  store i1 %119, i1* @cf

; 0x20000012a6
  store volatile i64 137438958246, i64* @_asm_program_counter
  %120 = load i64, i64* @r12
  %121 = load i64, i64* @rcx
  %122 = add i64 %120, %121
  %123 = and i64 %120, 15
  %124 = and i64 %121, 15
  %125 = add i64 %123, %124
  %126 = icmp ugt i64 %125, 15
  %127 = icmp ult i64 %122, %120
  %128 = xor i64 %120, %122
  %129 = xor i64 %121, %122
  %130 = and i64 %128, %129
  %131 = icmp slt i64 %130, 0
  store i1 %126, i1* @az
  store i1 %127, i1* @cf
  store i1 %131, i1* @of
  %132 = icmp eq i64 %122, 0
  store i1 %132, i1* @zf
  %133 = icmp slt i64 %122, 0
  store i1 %133, i1* @sf
  %134 = trunc i64 %122 to i8
  %135 = call i8 @llvm.ctpop.i8(i8 %134)
  %136 = and i8 %135, 1
  %137 = icmp eq i8 %136, 0
  store i1 %137, i1* @pf
  store i64 %122, i64* @r12

; 0x20000012a9
  store volatile i64 137438958249, i64* @_asm_program_counter
  %138 = load i64, i64* @rdx
  %139 = load i1, i1* @of
  %140 = lshr i64 %138, 3
  %141 = icmp eq i64 %140, 0
  store i1 %141, i1* @zf
  %142 = icmp slt i64 %140, 0
  store i1 %142, i1* @sf
  %143 = trunc i64 %140 to i8
  %144 = call i8 @llvm.ctpop.i8(i8 %143)
  %145 = and i8 %144, 1
  %146 = icmp eq i8 %145, 0
  store i1 %146, i1* @pf
  store i64 %140, i64* @rdx
  %147 = and i64 4, %138
  %148 = icmp ne i64 %147, 0
  store i1 %148, i1* @cf
  %149 = icmp slt i64 %138, 0
  %150 = select i1 false, i1 %149, i1 %139
  store i1 %150, i1* @of

; 0x20000012ad
  store volatile i64 137438958253, i64* @_asm_program_counter
  %151 = load i64, i64* @rdx
  %152 = and i64 %151, -2
  store i1 false, i1* @az
  store i1 false, i1* @cf
  store i1 false, i1* @of
  %153 = icmp eq i64 %152, 0
  store i1 %153, i1* @zf
  %154 = icmp slt i64 %152, 0
  store i1 %154, i1* @sf
  %155 = trunc i64 %152 to i8
  %156 = call i8 @llvm.ctpop.i8(i8 %155)
  %157 = and i8 %156, 1
  %158 = icmp eq i8 %157, 0
  store i1 %158, i1* @pf
  store i64 %152, i64* @rdx

; 0x20000012b1
  store volatile i64 137438958257, i64* @_asm_program_counter
  %159 = load i64, i64* @rdx
  %160 = load i64, i64* @rdx
  %161 = mul i64 %160, 8
  %162 = add i64 %159, %161
  store i64 %162, i64* @rax

; 0x20000012b5
  store volatile i64 137438958261, i64* @_asm_program_counter
  %163 = load i64, i64* @rax
  %164 = sub i64 0, %163
  %165 = and i64 %163, 15
  %166 = sub i64 0, %165
  %167 = icmp ugt i64 %166, 15
  %168 = icmp ne i64 %163, 0
  store i1 %167, i1* @az
  store i1 %168, i1* @cf
  store i1 false, i1* @of
  %169 = icmp eq i64 %164, 0
  store i1 %169, i1* @zf
  %170 = icmp slt i64 %164, 0
  store i1 %170, i1* @sf
  %171 = trunc i64 %164 to i8
  %172 = call i8 @llvm.ctpop.i8(i8 %171)
  %173 = and i8 %172, 1
  %174 = icmp eq i8 %173, 0
  store i1 %174, i1* @pf
  store i64 %164, i64* @rax

; 0x20000012b8
  store volatile i64 137438958264, i64* @_asm_program_counter
  %175 = load i64, i64* @r14
  %176 = load i64, i64* @rax
  %177 = add i64 %175, %176
  %178 = and i64 %175, 15
  %179 = and i64 %176, 15
  %180 = add i64 %178, %179
  %181 = icmp ugt i64 %180, 15
  %182 = icmp ult i64 %177, %175
  %183 = xor i64 %175, %177
  %184 = xor i64 %176, %177
  %185 = and i64 %183, %184
  %186 = icmp slt i64 %185, 0
  store i1 %181, i1* @az
  store i1 %182, i1* @cf
  store i1 %186, i1* @of
  %187 = icmp eq i64 %177, 0
  store i1 %187, i1* @zf
  %188 = icmp slt i64 %177, 0
  store i1 %188, i1* @sf
  %189 = trunc i64 %177 to i8
  %190 = call i8 @llvm.ctpop.i8(i8 %189)
  %191 = and i8 %190, 1
  %192 = icmp eq i8 %191, 0
  store i1 %192, i1* @pf
  store i64 %177, i64* @r14

; 0x20000012bb
  store volatile i64 137438958267, i64* @_asm_program_counter
  %193 = load i64, i64* @r14
  %194 = add i64 %193, -2
  %195 = and i64 %193, 15
  %196 = add i64 %195, 14
  %197 = icmp ugt i64 %196, 15
  %198 = icmp ult i64 %194, %193
  %199 = xor i64 %193, %194
  %200 = xor i64 -2, %194
  %201 = and i64 %199, %200
  %202 = icmp slt i64 %201, 0
  store i1 %197, i1* @az
  store i1 %198, i1* @cf
  store i1 %202, i1* @of
  %203 = icmp eq i64 %194, 0
  store i1 %203, i1* @zf
  %204 = icmp slt i64 %194, 0
  store i1 %204, i1* @sf
  %205 = trunc i64 %194 to i8
  %206 = call i8 @llvm.ctpop.i8(i8 %205)
  %207 = and i8 %206, 1
  %208 = icmp eq i8 %207, 0
  store i1 %208, i1* @pf
  store i64 %194, i64* @r14

; 0x20000012bf
  store volatile i64 137438958271, i64* @_asm_program_counter
  %209 = load i64, i64* @r14
  %210 = sub i64 %209, 2
  %211 = and i64 %209, 15
  %212 = sub i64 %211, 2
  %213 = icmp ugt i64 %212, 15
  %214 = icmp ult i64 %209, 2
  %215 = xor i64 %209, 2
  %216 = xor i64 %209, %210
  %217 = and i64 %215, %216
  %218 = icmp slt i64 %217, 0
  store i1 %213, i1* @az
  store i1 %214, i1* @cf
  store i1 %218, i1* @of
  %219 = icmp eq i64 %210, 0
  store i1 %219, i1* @zf
  %220 = icmp slt i64 %210, 0
  store i1 %220, i1* @sf
  %221 = trunc i64 %210 to i8
  %222 = call i8 @llvm.ctpop.i8(i8 %221)
  %223 = and i8 %222, 1
  %224 = icmp eq i8 %223, 0
  store i1 %224, i1* @pf

; 0x20000012c3
  store volatile i64 137438958275, i64* @_asm_program_counter
  %225 = load i1, i1* @cf
  %226 = icmp eq i1 %225, false
  br i1 %226, label %dec_label_pc_2000001290, label %dec_label_pc_20000012c5

dec_label_pc_20000012c5:                          ; preds = %dec_label_pc_2000001290, %dec_label_pc_2000001250

; 0x20000012c5
  store volatile i64 137438958277, i64* @_asm_program_counter
  %227 = load i64, i64* @rbx
  %228 = trunc i64 %227 to i32
  %229 = and i32 %228, 1
  store i1 false, i1* @az
  store i1 false, i1* @cf
  store i1 false, i1* @of
  %230 = icmp eq i32 %229, 0
  store i1 %230, i1* @zf
  %231 = icmp slt i32 %229, 0
  store i1 %231, i1* @sf
  %232 = trunc i32 %229 to i8
  %233 = call i8 @llvm.ctpop.i8(i8 %232)
  %234 = and i8 %233, 1
  %235 = icmp eq i8 %234, 0
  store i1 %235, i1* @pf
  %236 = zext i32 %229 to i64
  store i64 %236, i64* @rbx

; 0x20000012c8
  store volatile i64 137438958280, i64* @_asm_program_counter
  %237 = load i64, i64* @rbx
  %238 = load i64, i64* @r12
  %239 = add i64 %237, %238
  %240 = and i64 %237, 15
  %241 = and i64 %238, 15
  %242 = add i64 %240, %241
  %243 = icmp ugt i64 %242, 15
  %244 = icmp ult i64 %239, %237
  %245 = xor i64 %237, %239
  %246 = xor i64 %238, %239
  %247 = and i64 %245, %246
  %248 = icmp slt i64 %247, 0
  store i1 %243, i1* @az
  store i1 %244, i1* @cf
  store i1 %248, i1* @of
  %249 = icmp eq i64 %239, 0
  store i1 %249, i1* @zf
  %250 = icmp slt i64 %239, 0
  store i1 %250, i1* @sf
  %251 = trunc i64 %239 to i8
  %252 = call i8 @llvm.ctpop.i8(i8 %251)
  %253 = and i8 %252, 1
  %254 = icmp eq i8 %253, 0
  store i1 %254, i1* @pf
  store i64 %239, i64* @rbx

; 0x20000012cb
  store volatile i64 137438958283, i64* @_asm_program_counter
  %255 = load i64, i64* @rbx
  %256 = load i64, i64* @r14
  %257 = add i64 %255, %256
  %258 = and i64 %255, 15
  %259 = and i64 %256, 15
  %260 = add i64 %258, %259
  %261 = icmp ugt i64 %260, 15
  %262 = icmp ult i64 %257, %255
  %263 = xor i64 %255, %257
  %264 = xor i64 %256, %257
  %265 = and i64 %263, %264
  %266 = icmp slt i64 %265, 0
  store i1 %261, i1* @az
  store i1 %262, i1* @cf
  store i1 %266, i1* @of
  %267 = icmp eq i64 %257, 0
  store i1 %267, i1* @zf
  %268 = icmp slt i64 %257, 0
  store i1 %268, i1* @sf
  %269 = trunc i64 %257 to i8
  %270 = call i8 @llvm.ctpop.i8(i8 %269)
  %271 = and i8 %270, 1
  %272 = icmp eq i8 %271, 0
  store i1 %272, i1* @pf
  store i64 %257, i64* @rbx

; 0x20000012ce
  store volatile i64 137438958286, i64* @_asm_program_counter
  %273 = load i64, i64* @rbx
  store i64 %273, i64* @rax

; 0x20000012d1
  store volatile i64 137438958289, i64* @_asm_program_counter
  %274 = load i64, i64* @rsp
  %275 = add i64 %274, 8
  %276 = and i64 %274, 15
  %277 = add i64 %276, 8
  %278 = icmp ugt i64 %277, 15
  %279 = icmp ult i64 %275, %274
  %280 = xor i64 %274, %275
  %281 = xor i64 8, %275
  %282 = and i64 %280, %281
  %283 = icmp slt i64 %282, 0
  store i1 %278, i1* @az
  store i1 %279, i1* @cf
  store i1 %283, i1* @of
  %284 = icmp eq i64 %275, 0
  store i1 %284, i1* @zf
  %285 = icmp slt i64 %275, 0
  store i1 %285, i1* @sf
  %286 = trunc i64 %275 to i8
  %287 = call i8 @llvm.ctpop.i8(i8 %286)
  %288 = and i8 %287, 1
  %289 = icmp eq i8 %288, 0
  store i1 %289, i1* @pf
  store i64 %275, i64* @rsp

; 0x20000012d5
  store volatile i64 137438958293, i64* @_asm_program_counter
  %290 = load i64, i64* @rsp
  %291 = inttoptr i64 %290 to i64*
  %292 = load i64, i64* %291
  store i64 %292, i64* @rbx
  %293 = add i64 %290, 8
  store i64 %293, i64* @rsp

; 0x20000012d6
  store volatile i64 137438958294, i64* @_asm_program_counter
  %294 = load i64, i64* @rsp
  %295 = inttoptr i64 %294 to i64*
  %296 = load i64, i64* %295
  store i64 %296, i64* @r12
  %297 = add i64 %294, 8
  store i64 %297, i64* @rsp

; 0x20000012d8
  store volatile i64 137438958296, i64* @_asm_program_counter
  %298 = load i64, i64* @rsp
  %299 = inttoptr i64 %298 to i64*
  %300 = load i64, i64* %299
  store i64 %300, i64* @r14
  %301 = add i64 %298, 8
  store i64 %301, i64* @rsp

; 0x20000012da
  store volatile i64 137438958298, i64* @_asm_program_counter
  %302 = load i64, i64* @rsp
  %303 = inttoptr i64 %302 to i64*
  %304 = load i64, i64* %303
  store i64 %304, i64* @r15
  %305 = add i64 %302, 8
  store i64 %305, i64* @rsp

; 0x20000012dc
  store volatile i64 137438958300, i64* @_asm_program_counter
  ret i64 undef
}

define i64 @function_20000012e0() {
dec_label_pc_20000012e0:

; 0x20000012e0
  store volatile i64 137438958304, i64* @_asm_program_counter
  %0 = load i64, i64* @rdi
  %1 = load i64, i64* @rsi
  %2 = mul i64 %1, 1
  %3 = add i64 %0, %2
  store i64 %3, i64* @rax

; 0x20000012e4
  store volatile i64 137438958308, i64* @_asm_program_counter
  %4 = load i64, i64* @rax
  %5 = load i64, i64* @rsp
  %6 = add i64 %5, -72
  %7 = inttoptr i64 %6 to i64*
  store i64 %4, i64* %7

; 0x20000012e9
  store volatile i64 137438958313, i64* @_asm_program_counter
  %8 = load i64, i64* @rsi
  %9 = load i64, i64* @rdi
  %10 = mul i64 %9, 2
  %11 = add i64 %8, %10
  store i64 %11, i64* @rax

; 0x20000012ed
  store volatile i64 137438958317, i64* @_asm_program_counter
  %12 = load i64, i64* @rax
  %13 = load i64, i64* @rsp
  %14 = add i64 %13, -64
  %15 = inttoptr i64 %14 to i64*
  store i64 %12, i64* %15

; 0x20000012f2
  store volatile i64 137438958322, i64* @_asm_program_counter
  %16 = load i64, i64* @rdi
  %17 = load i64, i64* @rdi
  %18 = mul i64 %17, 2
  %19 = add i64 %16, %18
  store i64 %19, i64* @rax

; 0x20000012f6
  store volatile i64 137438958326, i64* @_asm_program_counter
  %20 = load i64, i64* @rax
  %21 = load i64, i64* @rsi
  %22 = mul i64 %21, 1
  %23 = add i64 %20, %22
  store i64 %23, i64* @rcx

; 0x20000012fa
  store volatile i64 137438958330, i64* @_asm_program_counter
  %24 = load i64, i64* @rcx
  %25 = load i64, i64* @rsp
  %26 = add i64 %25, -56
  %27 = inttoptr i64 %26 to i64*
  store i64 %24, i64* %27

; 0x20000012ff
  store volatile i64 137438958335, i64* @_asm_program_counter
  %28 = load i64, i64* @rsi
  %29 = load i64, i64* @rdi
  %30 = mul i64 %29, 4
  %31 = add i64 %28, %30
  store i64 %31, i64* @rcx

; 0x2000001303
  store volatile i64 137438958339, i64* @_asm_program_counter
  %32 = load i64, i64* @rcx
  %33 = load i64, i64* @rsp
  %34 = add i64 %33, -48
  %35 = inttoptr i64 %34 to i64*
  store i64 %32, i64* %35

; 0x2000001308
  store volatile i64 137438958344, i64* @_asm_program_counter
  %36 = load i64, i64* @rdi
  %37 = load i64, i64* @rdi
  %38 = mul i64 %37, 4
  %39 = add i64 %36, %38
  store i64 %39, i64* @rcx

; 0x200000130c
  store volatile i64 137438958348, i64* @_asm_program_counter
  %40 = load i64, i64* @rcx
  %41 = load i64, i64* @rsi
  %42 = add i64 %40, %41
  %43 = and i64 %40, 15
  %44 = and i64 %41, 15
  %45 = add i64 %43, %44
  %46 = icmp ugt i64 %45, 15
  %47 = icmp ult i64 %42, %40
  %48 = xor i64 %40, %42
  %49 = xor i64 %41, %42
  %50 = and i64 %48, %49
  %51 = icmp slt i64 %50, 0
  store i1 %46, i1* @az
  store i1 %47, i1* @cf
  store i1 %51, i1* @of
  %52 = icmp eq i64 %42, 0
  store i1 %52, i1* @zf
  %53 = icmp slt i64 %42, 0
  store i1 %53, i1* @sf
  %54 = trunc i64 %42 to i8
  %55 = call i8 @llvm.ctpop.i8(i8 %54)
  %56 = and i8 %55, 1
  %57 = icmp eq i8 %56, 0
  store i1 %57, i1* @pf
  store i64 %42, i64* @rcx

; 0x200000130f
  store volatile i64 137438958351, i64* @_asm_program_counter
  %58 = load i64, i64* @rcx
  %59 = load i64, i64* @rsp
  %60 = add i64 %59, -40
  %61 = inttoptr i64 %60 to i64*
  store i64 %58, i64* %61

; 0x2000001314
  store volatile i64 137438958356, i64* @_asm_program_counter
  %62 = load i64, i64* @rsi
  %63 = load i64, i64* @rax
  %64 = mul i64 %63, 2
  %65 = add i64 %62, %64
  store i64 %65, i64* @rax

; 0x2000001318
  store volatile i64 137438958360, i64* @_asm_program_counter
  %66 = load i64, i64* @rax
  %67 = load i64, i64* @rsp
  %68 = add i64 %67, -32
  %69 = inttoptr i64 %68 to i64*
  store i64 %66, i64* %69

; 0x200000131d
  store volatile i64 137438958365, i64* @_asm_program_counter
  %70 = load i64, i64* @rsi
  %71 = load i64, i64* @rdi
  %72 = mul i64 %71, 8
  %73 = add i64 %70, %72
  store i64 %73, i64* @rax

; 0x2000001321
  store volatile i64 137438958369, i64* @_asm_program_counter
  %74 = load i64, i64* @rax
  store i64 %74, i64* @rcx

; 0x2000001324
  store volatile i64 137438958372, i64* @_asm_program_counter
  %75 = load i64, i64* @rcx
  %76 = load i64, i64* @rdi
  %77 = sub i64 %75, %76
  %78 = and i64 %75, 15
  %79 = and i64 %76, 15
  %80 = sub i64 %78, %79
  %81 = icmp ugt i64 %80, 15
  %82 = icmp ult i64 %75, %76
  %83 = xor i64 %75, %76
  %84 = xor i64 %75, %77
  %85 = and i64 %83, %84
  %86 = icmp slt i64 %85, 0
  store i1 %81, i1* @az
  store i1 %82, i1* @cf
  store i1 %86, i1* @of
  %87 = icmp eq i64 %77, 0
  store i1 %87, i1* @zf
  %88 = icmp slt i64 %77, 0
  store i1 %88, i1* @sf
  %89 = trunc i64 %77 to i8
  %90 = call i8 @llvm.ctpop.i8(i8 %89)
  %91 = and i8 %90, 1
  %92 = icmp eq i8 %91, 0
  store i1 %92, i1* @pf
  store i64 %77, i64* @rcx

; 0x2000001327
  store volatile i64 137438958375, i64* @_asm_program_counter
  %93 = load i64, i64* @rcx
  %94 = load i64, i64* @rsp
  %95 = add i64 %94, -24
  %96 = inttoptr i64 %95 to i64*
  store i64 %93, i64* %96

; 0x200000132c
  store volatile i64 137438958380, i64* @_asm_program_counter
  %97 = load i64, i64* @rax
  %98 = load i64, i64* @rsp
  %99 = add i64 %98, -16
  %100 = inttoptr i64 %99 to i64*
  store i64 %97, i64* %100

; 0x2000001331
  store volatile i64 137438958385, i64* @_asm_program_counter
  store i64 137438966064, i64* @rax

; 0x2000001338
  store volatile i64 137438958392, i64* @_asm_program_counter
  %101 = load i64, i64* @rsp
  %102 = add i64 %101, -72
  store i64 %102, i64* @rdx

; 0x200000133d
  store volatile i64 137438958397, i64* @_asm_program_counter
  store i64 8, i64* @rcx

; 0x2000001342
  store volatile i64 137438958402, i64* @_asm_program_counter
  %103 = load i64, i64* @rdx
  store i64 %103, i64* @rsi

; 0x2000001345
  store volatile i64 137438958405, i64* @_asm_program_counter
  %104 = load i64, i64* @rax
  store i64 %104, i64* @rdi

; 0x2000001348
  store volatile i64 137438958408, i64* @_asm_program_counter
  %105 = load i64, i64* @rsi
  %106 = inttoptr i64 %105 to i8*
  %107 = load i64, i64* @rdi
  %108 = inttoptr i64 %107 to i8*
  %109 = load i64, i64* @rcx
  call void @__asm_rep_movsq_memcpy(i8* %108, i8* %106, i64 %109)
  %110 = load i1, i1* @df
  %111 = select i1 %110, i64 -8, i64 8
  %112 = mul i64 %111, %109
  %113 = add i64 %107, %112
  store i64 %113, i64* @rdi
  store i64 %113, i64* @rsi
  store i64 0, i64* @rcx

; 0x200000134b
  store volatile i64 137438958411, i64* @_asm_program_counter
  %114 = load i64, i64* @rsi
  %115 = load i64, i64* @rdx
  %116 = sub i64 %114, %115
  %117 = and i64 %114, 15
  %118 = and i64 %115, 15
  %119 = sub i64 %117, %118
  %120 = icmp ugt i64 %119, 15
  %121 = icmp ult i64 %114, %115
  %122 = xor i64 %114, %115
  %123 = xor i64 %114, %116
  %124 = and i64 %122, %123
  %125 = icmp slt i64 %124, 0
  store i1 %120, i1* @az
  store i1 %121, i1* @cf
  store i1 %125, i1* @of
  %126 = icmp eq i64 %116, 0
  store i1 %126, i1* @zf
  %127 = icmp slt i64 %116, 0
  store i1 %127, i1* @sf
  %128 = trunc i64 %116 to i8
  %129 = call i8 @llvm.ctpop.i8(i8 %128)
  %130 = and i8 %129, 1
  %131 = icmp eq i8 %130, 0
  store i1 %131, i1* @pf
  store i64 %116, i64* @rsi

; 0x200000134e
  store volatile i64 137438958414, i64* @_asm_program_counter
  %132 = load i64, i64* @rsi
  %133 = load i1, i1* @of
  %134 = lshr i64 %132, 3
  %135 = icmp eq i64 %134, 0
  store i1 %135, i1* @zf
  %136 = icmp slt i64 %134, 0
  store i1 %136, i1* @sf
  %137 = trunc i64 %134 to i8
  %138 = call i8 @llvm.ctpop.i8(i8 %137)
  %139 = and i8 %138, 1
  %140 = icmp eq i8 %139, 0
  store i1 %140, i1* @pf
  store i64 %134, i64* @rsi
  %141 = and i64 4, %132
  %142 = icmp ne i64 %141, 0
  store i1 %142, i1* @cf
  %143 = icmp slt i64 %132, 0
  %144 = select i1 false, i1 %143, i1 %133
  store i1 %144, i1* @of

; 0x2000001352
  store volatile i64 137438958418, i64* @_asm_program_counter
  %145 = load i64, i64* @rcx
  %146 = load i64, i64* @rsi
  %147 = sext i64 %146 to i128
  %148 = mul i128 %147, 1000
  %149 = trunc i128 %148 to i64
  store i64 %149, i64* @rcx
  %150 = trunc i128 %148 to i64
  %151 = sext i64 %150 to i128
  %152 = icmp ne i128 %148, %151
  store i1 %152, i1* @of
  store i1 %152, i1* @cf

; 0x2000001359
  store volatile i64 137438958425, i64* @_asm_program_counter
  %153 = load i64, i64* @rdi
  %154 = load i64, i64* @rax
  %155 = sub i64 %153, %154
  %156 = and i64 %153, 15
  %157 = and i64 %154, 15
  %158 = sub i64 %156, %157
  %159 = icmp ugt i64 %158, 15
  %160 = icmp ult i64 %153, %154
  %161 = xor i64 %153, %154
  %162 = xor i64 %153, %155
  %163 = and i64 %161, %162
  %164 = icmp slt i64 %163, 0
  store i1 %159, i1* @az
  store i1 %160, i1* @cf
  store i1 %164, i1* @of
  %165 = icmp eq i64 %155, 0
  store i1 %165, i1* @zf
  %166 = icmp slt i64 %155, 0
  store i1 %166, i1* @sf
  %167 = trunc i64 %155 to i8
  %168 = call i8 @llvm.ctpop.i8(i8 %167)
  %169 = and i8 %168, 1
  %170 = icmp eq i8 %169, 0
  store i1 %170, i1* @pf
  store i64 %155, i64* @rdi

; 0x200000135c
  store volatile i64 137438958428, i64* @_asm_program_counter
  %171 = load i64, i64* inttoptr (i64 137438966120 to i64*)
  store i64 %171, i64* @rax

; 0x2000001363
  store volatile i64 137438958435, i64* @_asm_program_counter
  %172 = load i64, i64* @rax
  %173 = load i64, i64* inttoptr (i64 137438966088 to i64*)
  %174 = add i64 %172, %173
  %175 = and i64 %172, 15
  %176 = and i64 %173, 15
  %177 = add i64 %175, %176
  %178 = icmp ugt i64 %177, 15
  %179 = icmp ult i64 %174, %172
  %180 = xor i64 %172, %174
  %181 = xor i64 %173, %174
  %182 = and i64 %180, %181
  %183 = icmp slt i64 %182, 0
  store i1 %178, i1* @az
  store i1 %179, i1* @cf
  store i1 %183, i1* @of
  %184 = icmp eq i64 %174, 0
  store i1 %184, i1* @zf
  %185 = icmp slt i64 %174, 0
  store i1 %185, i1* @sf
  %186 = trunc i64 %174 to i8
  %187 = call i8 @llvm.ctpop.i8(i8 %186)
  %188 = and i8 %187, 1
  %189 = icmp eq i8 %188, 0
  store i1 %189, i1* @pf
  store i64 %174, i64* @rax

; 0x200000136a
  store volatile i64 137438958442, i64* @_asm_program_counter
  %190 = load i64, i64* @rdi
  %191 = load i1, i1* @of
  %192 = ashr i64 %190, 3
  %193 = icmp eq i64 %192, 0
  store i1 %193, i1* @zf
  %194 = icmp slt i64 %192, 0
  store i1 %194, i1* @sf
  %195 = trunc i64 %192 to i8
  %196 = call i8 @llvm.ctpop.i8(i8 %195)
  %197 = and i8 %196, 1
  %198 = icmp eq i8 %197, 0
  store i1 %198, i1* @pf
  store i64 %192, i64* @rdi
  %199 = and i64 4, %190
  %200 = icmp ne i64 %199, 0
  store i1 %200, i1* @cf
  %201 = select i1 false, i1 false, i1 %191
  store i1 %201, i1* @of

; 0x200000136e
  store volatile i64 137438958446, i64* @_asm_program_counter
  %202 = load i64, i64* @rax
  %203 = load i64, i64* @rdi
  %204 = add i64 %202, %203
  %205 = and i64 %202, 15
  %206 = and i64 %203, 15
  %207 = add i64 %205, %206
  %208 = icmp ugt i64 %207, 15
  %209 = icmp ult i64 %204, %202
  %210 = xor i64 %202, %204
  %211 = xor i64 %203, %204
  %212 = and i64 %210, %211
  %213 = icmp slt i64 %212, 0
  store i1 %208, i1* @az
  store i1 %209, i1* @cf
  store i1 %213, i1* @of
  %214 = icmp eq i64 %204, 0
  store i1 %214, i1* @zf
  %215 = icmp slt i64 %204, 0
  store i1 %215, i1* @sf
  %216 = trunc i64 %204 to i8
  %217 = call i8 @llvm.ctpop.i8(i8 %216)
  %218 = and i8 %217, 1
  %219 = icmp eq i8 %218, 0
  store i1 %219, i1* @pf
  store i64 %204, i64* @rax

; 0x2000001371
  store volatile i64 137438958449, i64* @_asm_program_counter
  %220 = load i64, i64* @rax
  %221 = load i64, i64* @rcx
  %222 = add i64 %220, %221
  %223 = and i64 %220, 15
  %224 = and i64 %221, 15
  %225 = add i64 %223, %224
  %226 = icmp ugt i64 %225, 15
  %227 = icmp ult i64 %222, %220
  %228 = xor i64 %220, %222
  %229 = xor i64 %221, %222
  %230 = and i64 %228, %229
  %231 = icmp slt i64 %230, 0
  store i1 %226, i1* @az
  store i1 %227, i1* @cf
  store i1 %231, i1* @of
  %232 = icmp eq i64 %222, 0
  store i1 %232, i1* @zf
  %233 = icmp slt i64 %222, 0
  store i1 %233, i1* @sf
  %234 = trunc i64 %222 to i8
  %235 = call i8 @llvm.ctpop.i8(i8 %234)
  %236 = and i8 %235, 1
  %237 = icmp eq i8 %236, 0
  store i1 %237, i1* @pf
  store i64 %222, i64* @rax

; 0x2000001374
  store volatile i64 137438958452, i64* @_asm_program_counter
  ret i64 undef
}

define i64 @function_2000001380() {
dec_label_pc_2000001380:

; 0x2000001380
  store volatile i64 137438958464, i64* @_asm_program_counter
  %0 = load i64, i64* @rsi
  store i64 %0, i64* @rax

; 0x2000001383
  store volatile i64 137438958467, i64* @_asm_program_counter
  %1 = load i64, i64* @rax
  %2 = sub i64 0, %1
  %3 = and i64 %1, 15
  %4 = sub i64 0, %3
  %5 = icmp ugt i64 %4, 15
  %6 = icmp ne i64 %1, 0
  store i1 %5, i1* @az
  store i1 %6, i1* @cf
  store i1 false, i1* @of
  %7 = icmp eq i64 %2, 0
  store i1 %7, i1* @zf
  %8 = icmp slt i64 %2, 0
  store i1 %8, i1* @sf
  %9 = trunc i64 %2 to i8
  %10 = call i8 @llvm.ctpop.i8(i8 %9)
  %11 = and i8 %10, 1
  %12 = icmp eq i8 %11, 0
  store i1 %12, i1* @pf
  store i64 %2, i64* @rax

; 0x2000001386
  store volatile i64 137438958470, i64* @_asm_program_counter
  %13 = load i64, i64* @rcx
  %14 = trunc i64 %13 to i32
  %15 = load i64, i64* @rcx
  %16 = trunc i64 %15 to i32
  %17 = xor i32 %14, %16
  store i1 false, i1* @az
  store i1 false, i1* @cf
  store i1 false, i1* @of
  %18 = icmp eq i32 %17, 0
  store i1 %18, i1* @zf
  %19 = icmp slt i32 %17, 0
  store i1 %19, i1* @sf
  %20 = trunc i32 %17 to i8
  %21 = call i8 @llvm.ctpop.i8(i8 %20)
  %22 = and i8 %21, 1
  %23 = icmp eq i8 %22, 0
  store i1 %23, i1* @pf
  %24 = zext i32 %17 to i64
  store i64 %24, i64* @rcx

; 0x2000001388
  store volatile i64 137438958472, i64* @_asm_program_counter
  %25 = load i64, i64* @rdi
  %26 = load i64, i64* @rax
  %27 = sub i64 %25, %26
  %28 = and i64 %25, 15
  %29 = and i64 %26, 15
  %30 = sub i64 %28, %29
  %31 = icmp ugt i64 %30, 15
  %32 = icmp ult i64 %25, %26
  %33 = xor i64 %25, %26
  %34 = xor i64 %25, %27
  %35 = and i64 %33, %34
  %36 = icmp slt i64 %35, 0
  store i1 %31, i1* @az
  store i1 %32, i1* @cf
  store i1 %36, i1* @of
  %37 = icmp eq i64 %27, 0
  store i1 %37, i1* @zf
  %38 = icmp slt i64 %27, 0
  store i1 %38, i1* @sf
  %39 = trunc i64 %27 to i8
  %40 = call i8 @llvm.ctpop.i8(i8 %39)
  %41 = and i8 %40, 1
  %42 = icmp eq i8 %41, 0
  store i1 %42, i1* @pf

; 0x200000138b
  store volatile i64 137438958475, i64* @_asm_program_counter
  %43 = load i1, i1* @zf
  %44 = load i1, i1* @sf
  %45 = load i1, i1* @of
  %46 = icmp ne i1 %44, %45
  %47 = or i1 %43, %46
  %48 = zext i1 %47 to i8
  %49 = zext i8 %48 to i64
  %50 = load i64, i64* @rcx
  %51 = and i64 %50, -256
  %52 = or i64 %51, %49
  store i64 %52, i64* @rcx

; 0x200000138e
  store volatile i64 137438958478, i64* @_asm_program_counter
  %53 = load i64, i64* @rax
  %54 = trunc i64 %53 to i32
  %55 = load i64, i64* @rax
  %56 = trunc i64 %55 to i32
  %57 = xor i32 %54, %56
  store i1 false, i1* @az
  store i1 false, i1* @cf
  store i1 false, i1* @of
  %58 = icmp eq i32 %57, 0
  store i1 %58, i1* @zf
  %59 = icmp slt i32 %57, 0
  store i1 %59, i1* @sf
  %60 = trunc i32 %57 to i8
  %61 = call i8 @llvm.ctpop.i8(i8 %60)
  %62 = and i8 %61, 1
  %63 = icmp eq i8 %62, 0
  store i1 %63, i1* @pf
  %64 = zext i32 %57 to i64
  store i64 %64, i64* @rax

; 0x2000001390
  store volatile i64 137438958480, i64* @_asm_program_counter
  %65 = load i64, i64* @rdx
  %66 = trunc i64 %65 to i32
  %67 = load i64, i64* @rdx
  %68 = trunc i64 %67 to i32
  %69 = xor i32 %66, %68
  store i1 false, i1* @az
  store i1 false, i1* @cf
  store i1 false, i1* @of
  %70 = icmp eq i32 %69, 0
  store i1 %70, i1* @zf
  %71 = icmp slt i32 %69, 0
  store i1 %71, i1* @sf
  %72 = trunc i32 %69 to i8
  %73 = call i8 @llvm.ctpop.i8(i8 %72)
  %74 = and i8 %73, 1
  %75 = icmp eq i8 %74, 0
  store i1 %75, i1* @pf
  %76 = zext i32 %69 to i64
  store i64 %76, i64* @rdx

; 0x2000001392
  store volatile i64 137438958482, i64* @_asm_program_counter
  %77 = load i64, i64* @rdi
  %78 = load i64, i64* @rsi
  %79 = sub i64 %77, %78
  %80 = and i64 %77, 15
  %81 = and i64 %78, 15
  %82 = sub i64 %80, %81
  %83 = icmp ugt i64 %82, 15
  %84 = icmp ult i64 %77, %78
  %85 = xor i64 %77, %78
  %86 = xor i64 %77, %79
  %87 = and i64 %85, %86
  %88 = icmp slt i64 %87, 0
  store i1 %83, i1* @az
  store i1 %84, i1* @cf
  store i1 %88, i1* @of
  %89 = icmp eq i64 %79, 0
  store i1 %89, i1* @zf
  %90 = icmp slt i64 %79, 0
  store i1 %90, i1* @sf
  %91 = trunc i64 %79 to i8
  %92 = call i8 @llvm.ctpop.i8(i8 %91)
  %93 = and i8 %92, 1
  %94 = icmp eq i8 %93, 0
  store i1 %94, i1* @pf

; 0x2000001395
  store volatile i64 137438958485, i64* @_asm_program_counter
  %95 = load i1, i1* @sf
  %96 = load i1, i1* @of
  %97 = icmp ne i1 %95, %96
  %98 = zext i1 %97 to i8
  %99 = zext i8 %98 to i64
  %100 = load i64, i64* @rax
  %101 = and i64 %100, -256
  %102 = or i64 %101, %99
  store i64 %102, i64* @rax

; 0x2000001398
  store volatile i64 137438958488, i64* @_asm_program_counter
  %103 = load i1, i1* @cf
  %104 = load i1, i1* @zf
  %105 = or i1 %103, %104
  %106 = xor i1 %105, true
  %107 = zext i1 %106 to i8
  %108 = zext i8 %107 to i64
  %109 = load i64, i64* @rdx
  %110 = and i64 %109, -256
  %111 = or i64 %110, %108
  store i64 %111, i64* @rdx

; 0x200000139b
  store volatile i64 137438958491, i64* @_asm_program_counter
  %112 = load i64, i64* @rax
  %113 = trunc i64 %112 to i32
  %114 = load i64, i64* @rax
  %115 = trunc i64 %114 to i32
  %116 = add i32 %113, %115
  %117 = and i32 %113, 15
  %118 = and i32 %115, 15
  %119 = add i32 %117, %118
  %120 = icmp ugt i32 %119, 15
  %121 = icmp ult i32 %116, %113
  %122 = xor i32 %113, %116
  %123 = xor i32 %115, %116
  %124 = and i32 %122, %123
  %125 = icmp slt i32 %124, 0
  store i1 %120, i1* @az
  store i1 %121, i1* @cf
  store i1 %125, i1* @of
  %126 = icmp eq i32 %116, 0
  store i1 %126, i1* @zf
  %127 = icmp slt i32 %116, 0
  store i1 %127, i1* @sf
  %128 = trunc i32 %116 to i8
  %129 = call i8 @llvm.ctpop.i8(i8 %128)
  %130 = and i8 %129, 1
  %131 = icmp eq i8 %130, 0
  store i1 %131, i1* @pf
  %132 = zext i32 %116 to i64
  store i64 %132, i64* @rax

; 0x200000139d
  store volatile i64 137438958493, i64* @_asm_program_counter
  %133 = load i64, i64* @rcx
  %134 = trunc i64 %133 to i32
  %135 = load i1, i1* @of
  %136 = shl i32 %134, 2
  %137 = icmp eq i32 %136, 0
  store i1 %137, i1* @zf
  %138 = icmp slt i32 %136, 0
  store i1 %138, i1* @sf
  %139 = trunc i32 %136 to i8
  %140 = call i8 @llvm.ctpop.i8(i8 %139)
  %141 = and i8 %140, 1
  %142 = icmp eq i8 %141, 0
  store i1 %142, i1* @pf
  %143 = zext i32 %136 to i64
  store i64 %143, i64* @rcx
  %144 = shl i32 %134, 1
  %145 = lshr i32 %144, 31
  %146 = trunc i32 %145 to i1
  store i1 %146, i1* @cf
  %147 = lshr i32 %136, 31
  %148 = icmp ne i32 %147, %145
  %149 = select i1 false, i1 %148, i1 %135
  store i1 %149, i1* @of

; 0x20000013a0
  store volatile i64 137438958496, i64* @_asm_program_counter
  %150 = load i64, i64* @rdi
  store i64 %150, i64* @r8

; 0x20000013a3
  store volatile i64 137438958499, i64* @_asm_program_counter
  %151 = load i64, i64* @r8
  %152 = load i64, i64* @rsi
  %153 = add i64 %151, %152
  %154 = and i64 %151, 15
  %155 = and i64 %152, 15
  %156 = add i64 %154, %155
  %157 = icmp ugt i64 %156, 15
  %158 = icmp ult i64 %153, %151
  %159 = xor i64 %151, %153
  %160 = xor i64 %152, %153
  %161 = and i64 %159, %160
  %162 = icmp slt i64 %161, 0
  store i1 %157, i1* @az
  store i1 %158, i1* @cf
  store i1 %162, i1* @of
  %163 = icmp eq i64 %153, 0
  store i1 %163, i1* @zf
  %164 = icmp slt i64 %153, 0
  store i1 %164, i1* @sf
  %165 = trunc i64 %153 to i8
  %166 = call i8 @llvm.ctpop.i8(i8 %165)
  %167 = and i8 %166, 1
  %168 = icmp eq i8 %167, 0
  store i1 %168, i1* @pf
  store i64 %153, i64* @r8

; 0x20000013a6
  store volatile i64 137438958502, i64* @_asm_program_counter
  %169 = load i64, i64* @rcx
  %170 = load i64, i64* @rax
  %171 = load i1, i1* @cf
  %172 = zext i1 %171 to i64
  %173 = add i64 %169, %170
  %174 = add i64 %173, %172
  %175 = and i64 %169, 15
  %176 = and i64 %170, 15
  %177 = add i64 %175, %176
  %178 = add i64 %177, %172
  %179 = icmp ugt i64 %178, 15
  %180 = add i64 %174, %172
  %181 = xor i64 %169, %180
  %182 = xor i64 %170, %180
  %183 = and i64 %181, %182
  %184 = icmp slt i64 %183, 0
  store i1 %179, i1* @az
  store i1 %184, i1* @of
  %185 = icmp eq i64 %174, 0
  store i1 %185, i1* @zf
  %186 = icmp slt i64 %174, 0
  store i1 %186, i1* @sf
  %187 = trunc i64 %174 to i8
  %188 = call i8 @llvm.ctpop.i8(i8 %187)
  %189 = and i8 %188, 1
  %190 = icmp eq i8 %189, 0
  store i1 %190, i1* @pf
  %191 = add i64 %169, %170
  %192 = add i64 %191, %172
  %193 = icmp ule i64 %192, %169
  %194 = icmp ult i64 %191, %169
  %195 = trunc i64 %172 to i1
  %196 = select i1 %195, i1 %193, i1 %194
  store i1 %196, i1* @cf
  store i64 %174, i64* @rcx

; 0x20000013a9
  store volatile i64 137438958505, i64* @_asm_program_counter
  %197 = load i64, i64* @rcx
  %198 = load i64, i64* @rdx
  %199 = mul i64 %198, 8
  %200 = add i64 %197, %199
  store i64 %200, i64* @rcx

; 0x20000013ad
  store volatile i64 137438958509, i64* @_asm_program_counter
  %201 = load i64, i64* @rdx
  %202 = trunc i64 %201 to i32
  %203 = load i64, i64* @rdx
  %204 = trunc i64 %203 to i32
  %205 = xor i32 %202, %204
  store i1 false, i1* @az
  store i1 false, i1* @cf
  store i1 false, i1* @of
  %206 = icmp eq i32 %205, 0
  store i1 %206, i1* @zf
  %207 = icmp slt i32 %205, 0
  store i1 %207, i1* @sf
  %208 = trunc i32 %205 to i8
  %209 = call i8 @llvm.ctpop.i8(i8 %208)
  %210 = and i8 %209, 1
  %211 = icmp eq i8 %210, 0
  store i1 %211, i1* @pf
  %212 = zext i32 %205 to i64
  store i64 %212, i64* @rdx

; 0x20000013af
  store volatile i64 137438958511, i64* @_asm_program_counter
  %213 = load i64, i64* @rdi
  %214 = trunc i64 %213 to i32
  %215 = load i64, i64* @rsi
  %216 = trunc i64 %215 to i32
  %217 = sub i32 %214, %216
  %218 = and i32 %214, 15
  %219 = and i32 %216, 15
  %220 = sub i32 %218, %219
  %221 = icmp ugt i32 %220, 15
  %222 = icmp ult i32 %214, %216
  %223 = xor i32 %214, %216
  %224 = xor i32 %214, %217
  %225 = and i32 %223, %224
  %226 = icmp slt i32 %225, 0
  store i1 %221, i1* @az
  store i1 %222, i1* @cf
  store i1 %226, i1* @of
  %227 = icmp eq i32 %217, 0
  store i1 %227, i1* @zf
  %228 = icmp slt i32 %217, 0
  store i1 %228, i1* @sf
  %229 = trunc i32 %217 to i8
  %230 = call i8 @llvm.ctpop.i8(i8 %229)
  %231 = and i8 %230, 1
  %232 = icmp eq i8 %231, 0
  store i1 %232, i1* @pf

; 0x20000013b1
  store volatile i64 137438958513, i64* @_asm_program_counter
  %233 = load i1, i1* @sf
  %234 = load i1, i1* @of
  %235 = icmp ne i1 %233, %234
  %236 = zext i1 %235 to i8
  %237 = zext i8 %236 to i64
  %238 = load i64, i64* @rdx
  %239 = and i64 %238, -256
  %240 = or i64 %239, %237
  store i64 %240, i64* @rdx

; 0x20000013b4
  store volatile i64 137438958516, i64* @_asm_program_counter
  %241 = load i64, i64* @rdx
  %242 = trunc i64 %241 to i32
  %243 = load i1, i1* @of
  %244 = shl i32 %242, 4
  %245 = icmp eq i32 %244, 0
  store i1 %245, i1* @zf
  %246 = icmp slt i32 %244, 0
  store i1 %246, i1* @sf
  %247 = trunc i32 %244 to i8
  %248 = call i8 @llvm.ctpop.i8(i8 %247)
  %249 = and i8 %248, 1
  %250 = icmp eq i8 %249, 0
  store i1 %250, i1* @pf
  %251 = zext i32 %244 to i64
  store i64 %251, i64* @rdx
  %252 = shl i32 %242, 3
  %253 = lshr i32 %252, 31
  %254 = trunc i32 %253 to i1
  store i1 %254, i1* @cf
  %255 = lshr i32 %244, 31
  %256 = icmp ne i32 %255, %253
  %257 = select i1 false, i1 %256, i1 %243
  store i1 %257, i1* @of

; 0x20000013b7
  store volatile i64 137438958519, i64* @_asm_program_counter
  %258 = load i64, i64* @rax
  %259 = trunc i64 %258 to i32
  %260 = load i64, i64* @rax
  %261 = trunc i64 %260 to i32
  %262 = xor i32 %259, %261
  store i1 false, i1* @az
  store i1 false, i1* @cf
  store i1 false, i1* @of
  %263 = icmp eq i32 %262, 0
  store i1 %263, i1* @zf
  %264 = icmp slt i32 %262, 0
  store i1 %264, i1* @sf
  %265 = trunc i32 %262 to i8
  %266 = call i8 @llvm.ctpop.i8(i8 %265)
  %267 = and i8 %266, 1
  %268 = icmp eq i8 %267, 0
  store i1 %268, i1* @pf
  %269 = zext i32 %262 to i64
  store i64 %269, i64* @rax

; 0x20000013b9
  store volatile i64 137438958521, i64* @_asm_program_counter
  %270 = load i64, i64* @rdi
  %271 = trunc i64 %270 to i8
  %272 = load i64, i64* @rsi
  %273 = trunc i64 %272 to i8
  %274 = sub i8 %271, %273
  %275 = and i8 %271, 15
  %276 = and i8 %273, 15
  %277 = sub i8 %275, %276
  %278 = icmp ugt i8 %277, 15
  %279 = icmp ult i8 %271, %273
  %280 = xor i8 %271, %273
  %281 = xor i8 %271, %274
  %282 = and i8 %280, %281
  %283 = icmp slt i8 %282, 0
  store i1 %278, i1* @az
  store i1 %279, i1* @cf
  store i1 %283, i1* @of
  %284 = icmp eq i8 %274, 0
  store i1 %284, i1* @zf
  %285 = icmp slt i8 %274, 0
  store i1 %285, i1* @sf
  %286 = call i8 @llvm.ctpop.i8(i8 %274)
  %287 = and i8 %286, 1
  %288 = icmp eq i8 %287, 0
  store i1 %288, i1* @pf

; 0x20000013bc
  store volatile i64 137438958524, i64* @_asm_program_counter
  %289 = load i1, i1* @sf
  %290 = load i1, i1* @of
  %291 = icmp eq i1 %289, %290
  %292 = zext i1 %291 to i8
  %293 = zext i8 %292 to i64
  %294 = load i64, i64* @rax
  %295 = and i64 %294, -256
  %296 = or i64 %295, %293
  store i64 %296, i64* @rax

; 0x20000013bf
  store volatile i64 137438958527, i64* @_asm_program_counter
  %297 = load i64, i64* @rax
  %298 = trunc i64 %297 to i32
  %299 = load i1, i1* @of
  %300 = shl i32 %298, 5
  %301 = icmp eq i32 %300, 0
  store i1 %301, i1* @zf
  %302 = icmp slt i32 %300, 0
  store i1 %302, i1* @sf
  %303 = trunc i32 %300 to i8
  %304 = call i8 @llvm.ctpop.i8(i8 %303)
  %305 = and i8 %304, 1
  %306 = icmp eq i8 %305, 0
  store i1 %306, i1* @pf
  %307 = zext i32 %300 to i64
  store i64 %307, i64* @rax
  %308 = shl i32 %298, 4
  %309 = lshr i32 %308, 31
  %310 = trunc i32 %309 to i1
  store i1 %310, i1* @cf
  %311 = lshr i32 %300, 31
  %312 = icmp ne i32 %311, %309
  %313 = select i1 false, i1 %312, i1 %299
  store i1 %313, i1* @of

; 0x20000013c2
  store volatile i64 137438958530, i64* @_asm_program_counter
  %314 = load i64, i64* @rax
  %315 = load i64, i64* @rdx
  %316 = or i64 %314, %315
  store i1 false, i1* @az
  store i1 false, i1* @cf
  store i1 false, i1* @of
  %317 = icmp eq i64 %316, 0
  store i1 %317, i1* @zf
  %318 = icmp slt i64 %316, 0
  store i1 %318, i1* @sf
  %319 = trunc i64 %316 to i8
  %320 = call i8 @llvm.ctpop.i8(i8 %319)
  %321 = and i8 %320, 1
  %322 = icmp eq i8 %321, 0
  store i1 %322, i1* @pf
  store i64 %316, i64* @rax

; 0x20000013c5
  store volatile i64 137438958533, i64* @_asm_program_counter
  %323 = load i64, i64* @rax
  %324 = load i64, i64* @rcx
  %325 = or i64 %323, %324
  store i1 false, i1* @az
  store i1 false, i1* @cf
  store i1 false, i1* @of
  %326 = icmp eq i64 %325, 0
  store i1 %326, i1* @zf
  %327 = icmp slt i64 %325, 0
  store i1 %327, i1* @sf
  %328 = trunc i64 %325 to i8
  %329 = call i8 @llvm.ctpop.i8(i8 %328)
  %330 = and i8 %329, 1
  %331 = icmp eq i8 %330, 0
  store i1 %331, i1* @pf
  store i64 %325, i64* @rax

; 0x20000013c8
  store volatile i64 137438958536, i64* @_asm_program_counter
  ret i64 undef
}

define i64 @function_20000013d0() {
dec_label_pc_20000013d0:

; 0x20000013d0
  store volatile i64 137438958544, i64* @_asm_program_counter
  %0 = load i64, i64* @rsi
  store i64 %0, i64* @rax

; 0x20000013d3
  store volatile i64 137438958547, i64* @_asm_program_counter
  %1 = load i64, i64* @rdi
  %2 = load i64, i64* @rax
  %3 = zext i64 %1 to i128
  %4 = zext i64 %2 to i128
  %5 = mul i128 %3, %4
  %6 = trunc i128 %5 to i64
  %7 = lshr i128 %5, 64
  %8 = trunc i128 %7 to i64
  %9 = icmp ne i64 %8, 0
  store i64 %6, i64* @rax
  store i64 %8, i64* @rdx
  store i1 %9, i1* @of
  store i1 %9, i1* @cf

; 0x20000013d6
  store volatile i64 137438958550, i64* @_asm_program_counter
  %10 = load i64, i64* @rax
  %11 = load i64, i64* @rdx
  %12 = xor i64 %10, %11
  store i1 false, i1* @az
  store i1 false, i1* @cf
  store i1 false, i1* @of
  %13 = icmp eq i64 %12, 0
  store i1 %13, i1* @zf
  %14 = icmp slt i64 %12, 0
  store i1 %14, i1* @sf
  %15 = trunc i64 %12 to i8
  %16 = call i8 @llvm.ctpop.i8(i8 %15)
  %17 = and i8 %16, 1
  %18 = icmp eq i8 %17, 0
  store i1 %18, i1* @pf
  store i64 %12, i64* @rax

; 0x20000013d9
  store volatile i64 137438958553, i64* @_asm_program_counter
  ret i64 undef
}

define i64 @function_20000013e0() {
dec_label_pc_20000013e0:

; 0x20000013e0
  store volatile i64 137438958560, i64* @_asm_program_counter
  store i64 6364136223846793005, i64* @rax

; 0x20000013ea
  store volatile i64 137438958570, i64* @_asm_program_counter
  %0 = load i64, i64* @rax
  %1 = load i64, i64* inttoptr (i64 137438966016 to i64*)
  %2 = sext i64 %0 to i128
  %3 = sext i64 %1 to i128
  %4 = mul i128 %2, %3
  %5 = trunc i128 %4 to i64
  store i64 %5, i64* @rax
  %6 = trunc i128 %4 to i64
  %7 = sext i64 %6 to i128
  %8 = icmp ne i128 %4, %7
  store i1 %8, i1* @of
  store i1 %8, i1* @cf

; 0x20000013f2
  store volatile i64 137438958578, i64* @_asm_program_counter
  %9 = load i64, i64* @rdi
  %10 = load i64, i64* @rsi
  %11 = xor i64 %9, %10
  store i1 false, i1* @az
  store i1 false, i1* @cf
  store i1 false, i1* @of
  %12 = icmp eq i64 %11, 0
  store i1 %12, i1* @zf
  %13 = icmp slt i64 %11, 0
  store i1 %13, i1* @sf
  %14 = trunc i64 %11 to i8
  %15 = call i8 @llvm.ctpop.i8(i8 %14)
  %16 = and i8 %15, 1
  %17 = icmp eq i8 %16, 0
  store i1 %17, i1* @pf
  store i64 %11, i64* @rdi

; 0x20000013f5
  store volatile i64 137438958581, i64* @_asm_program_counter
  %18 = load i64, i64* @rax
  %19 = load i64, i64* @rdi
  %20 = add i64 %18, %19
  %21 = and i64 %18, 15
  %22 = and i64 %19, 15
  %23 = add i64 %21, %22
  %24 = icmp ugt i64 %23, 15
  %25 = icmp ult i64 %20, %18
  %26 = xor i64 %18, %20
  %27 = xor i64 %19, %20
  %28 = and i64 %26, %27
  %29 = icmp slt i64 %28, 0
  store i1 %24, i1* @az
  store i1 %25, i1* @cf
  store i1 %29, i1* @of
  %30 = icmp eq i64 %20, 0
  store i1 %30, i1* @zf
  %31 = icmp slt i64 %20, 0
  store i1 %31, i1* @sf
  %32 = trunc i64 %20 to i8
  %33 = call i8 @llvm.ctpop.i8(i8 %32)
  %34 = and i8 %33, 1
  %35 = icmp eq i8 %34, 0
  store i1 %35, i1* @pf
  store i64 %20, i64* @rax

; 0x20000013f8
  store volatile i64 137438958584, i64* @_asm_program_counter
  %36 = load i64, i64* @rax
  store i64 %36, i64* inttoptr (i64 137438966016 to i64*)

; 0x20000013ff
  store volatile i64 137438958591, i64* @_asm_program_counter
  ret i64 undef
}

define i64 @function_2000001400() {
dec_label_pc_2000001400:

; 0x2000001400
  store volatile i64 137438958592, i64* @_asm_program_counter
  %0 = load i64, i64* @rsi
  %1 = load i64, i64* @rsi
  %2 = mul i64 %1, 2
  %3 = add i64 %0, %2
  store i64 %3, i64* @rax

; 0x2000001404
  store volatile i64 137438958596, i64* @_asm_program_counter
  %4 = load i64, i64* @rax
  %5 = load i64, i64* @rdi
  %6 = add i64 %4, %5
  %7 = and i64 %4, 15
  %8 = and i64 %5, 15
  %9 = add i64 %7, %8
  %10 = icmp ugt i64 %9, 15
  %11 = icmp ult i64 %6, %4
  %12 = xor i64 %4, %6
  %13 = xor i64 %5, %6
  %14 = and i64 %12, %13
  %15 = icmp slt i64 %14, 0
  store i1 %10, i1* @az
  store i1 %11, i1* @cf
  store i1 %15, i1* @of
  %16 = icmp eq i64 %6, 0
  store i1 %16, i1* @zf
  %17 = icmp slt i64 %6, 0
  store i1 %17, i1* @sf
  %18 = trunc i64 %6 to i8
  %19 = call i8 @llvm.ctpop.i8(i8 %18)
  %20 = and i8 %19, 1
  %21 = icmp eq i8 %20, 0
  store i1 %21, i1* @pf
  store i64 %6, i64* @rax

; 0x2000001407
  store volatile i64 137438958599, i64* @_asm_program_counter
  ret i64 undef
}

define i64 @function_2000001410() {
dec_label_pc_2000001410:

; 0x2000001410
  store volatile i64 137438958608, i64* @_asm_program_counter
  %0 = load i64, i64* @rdi
  %1 = load i64, i64* @rsi
  %2 = xor i64 %0, %1
  store i1 false, i1* @az
  store i1 false, i1* @cf
  store i1 false, i1* @of
  %3 = icmp eq i64 %2, 0
  store i1 %3, i1* @zf
  %4 = icmp slt i64 %2, 0
  store i1 %4, i1* @sf
  %5 = trunc i64 %2 to i8
  %6 = call i8 @llvm.ctpop.i8(i8 %5)
  %7 = and i8 %6, 1
  %8 = icmp eq i8 %7, 0
  store i1 %8, i1* @pf
  store i64 %2, i64* @rdi

; 0x2000001413
  store volatile i64 137438958611, i64* @_asm_program_counter
  store i64 -7046029254386353131, i64* @rax

; 0x200000141d
  store volatile i64 137438958621, i64* @_asm_program_counter
  %9 = load i64, i64* @rax
  %10 = load i64, i64* @rdi
  %11 = sext i64 %9 to i128
  %12 = sext i64 %10 to i128
  %13 = mul i128 %11, %12
  %14 = trunc i128 %13 to i64
  store i64 %14, i64* @rax
  %15 = trunc i128 %13 to i64
  %16 = sext i64 %15 to i128
  %17 = icmp ne i128 %13, %16
  store i1 %17, i1* @of
  store i1 %17, i1* @cf

; 0x2000001421
  store volatile i64 137438958625, i64* @_asm_program_counter
  ret i64 undef
}

define i64 @function_2000001430() {
dec_label_pc_2000001430:

; 0x2000001430
  store volatile i64 137438958640, i64* @_asm_program_counter
  %0 = load i64, i64* @rsi
  store i64 %0, i64* @rcx

; 0x2000001433
  store volatile i64 137438958643, i64* @_asm_program_counter
  %1 = load i64, i64* @rdi
  store i64 %1, i64* @rax

; 0x2000001436
  store volatile i64 137438958646, i64* @_asm_program_counter
  %2 = load i64, i64* @rax
  %3 = load i64, i64* @rcx
  %4 = trunc i64 %3 to i8
  %5 = zext i8 %4 to i64
  %6 = and i64 %5, 63
  %7 = load i1, i1* @of
  %8 = icmp eq i64 %6, 0
  br i1 %8, label %24, label %9

; <label>:9:                                      ; preds = %dec_label_pc_2000001430
  %10 = lshr i64 %2, %6
  %11 = icmp eq i64 %10, 0
  store i1 %11, i1* @zf
  %12 = icmp slt i64 %10, 0
  store i1 %12, i1* @sf
  %13 = trunc i64 %10 to i8
  %14 = call i8 @llvm.ctpop.i8(i8 %13)
  %15 = and i8 %14, 1
  %16 = icmp eq i8 %15, 0
  store i1 %16, i1* @pf
  store i64 %10, i64* @rax
  %17 = sub i64 %6, 1
  %18 = shl i64 1, %17
  %19 = and i64 %18, %2
  %20 = icmp ne i64 %19, 0
  store i1 %20, i1* @cf
  %21 = icmp eq i64 %6, 1
  %22 = icmp slt i64 %2, 0
  %23 = select i1 %21, i1 %22, i1 %7
  store i1 %23, i1* @of
  br label %24

; <label>:24:                                     ; preds = %dec_label_pc_2000001430, %9

; 0x2000001439
  store volatile i64 137438958649, i64* @_asm_program_counter
  ret i64 undef
}

define i64 @function_2000001450() {
dec_label_pc_2000001450:
  ret i64 undef
}

declare void @__pseudo_call(i64)

declare void @__pseudo_return(i64)

declare void @__pseudo_branch(i64)

declare void @__pseudo_cond_branch(i1, i64)

declare void @__frontend_reg_store.fpr(i3, x86_fp80)

declare x86_fp80 @__frontend_reg_load.fpr(i3)

; Function Attrs: nounwind readnone speculatable
declare i8 @llvm.ctpop.i8(i8) #0

declare void @__asm_rep_movsq_memcpy(i8*, i8*, i64)

attributes #0 = { nounwind readnone speculatable }
