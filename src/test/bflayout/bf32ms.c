struct __attribute__((gcc_struct)) r0 { int b0:6; char :4; char b2:8; long m3; char z; };
struct r1 { short m0; unsigned :1; double m2; short b3:1; long :12; char z; };
struct __attribute__((ms_struct)) r2 { int :23; unsigned b1:6; char :1; unsigned char :0; long b4:31; __attribute__((aligned(16))) long long :64; char z; };
struct __attribute__((gcc_struct)) r3 { __attribute__((packed)) long b0:1; unsigned short :0; unsigned char b2:8; long long :0; int m4; char z; };
struct __attribute__((ms_struct)) r4 { unsigned char b0:4; long m1; struct __attribute__((ms_struct)) { char b0:4; long long :0; __attribute__((aligned(16))) unsigned :32; int b3:1; char m4; char z; } m2; char z; };
struct r5 { char m0[3]; char :0; double m2; char z; };
union __attribute__((gcc_struct)) r6 { char m0; __attribute__((aligned(16))) int :16; char b2:1; short :12; __attribute__((aligned(1))) unsigned b4:15; char z; };
struct r7 { short :1; unsigned b1:31; unsigned char :5; char m3[3]; char m4; char z; };
struct r8 { __attribute__((packed)) short :0; char z; };
union __attribute__((packed)) r9 { char m0[3]; char z; };
union __attribute__((ms_struct)) r10 { int b0:18; int m1; char m2; short b3:10; char z; };
struct __attribute__((ms_struct)) r11 { long b0:30; struct __attribute__((packed)) __attribute__((gcc_struct)) { long long :0; char z; } m1; struct { char m0; __attribute__((packed)) unsigned long b1:5; char m2[3]; char z; } m2; signed char :0; __attribute__((aligned(2))) unsigned char b4:1; char z; };
union r12 { unsigned long :0; int m1; unsigned long b2:13; long long :0; short b4:15; char m5; char z; };
struct __attribute__((gcc_struct)) r13 { short m0; int m1; __attribute__((packed)) int :0; long b3:28; struct { long long :64; unsigned short :0; unsigned short :16; char z; } m4; char z; };
struct __attribute__((gcc_struct)) r14 { char m0[3]; char b1:4; double m2; long :16; char z; };
union r15 { signed char :0; int b1:1; long m2; int :18; __attribute__((aligned(16))) long :0; int m5; char z; };
struct __attribute__((gcc_struct)) r16 { unsigned char b0:4; __attribute__((packed)) _Bool :0; char b2:8; unsigned long b3:27; long m4; unsigned short :8; char z; };
struct r17 { long :16; short b1:14; long m2; char z; };
struct r18 { signed char b0:8; double m1; long long :50; unsigned long :1; struct __attribute__((ms_struct)) { __attribute__((aligned(8))) unsigned long b0:1; unsigned char b1:6; __attribute__((aligned(16))) _Bool :1; char z; } m4; long :10; char z; };
struct r19 { int m0; unsigned short :8; char m2[3]; int :15; char z; };
struct r20 { int m0; unsigned char :0; struct __attribute__((packed)) __attribute__((gcc_struct)) { long m0; char z; } m2; struct __attribute__((ms_struct)) { unsigned b0:28; signed char :0; char z; } m3; short m4; int m5; char z; };
struct r21 { __attribute__((aligned(1))) signed char :1; struct { double m0; char m1; short m2; __attribute__((packed)) long :16; char z; } m1; union { int m0; int :0; char z; } m2; char z; };
struct r22 { short :7; long m1; long b2:3; char z; };
struct __attribute__((gcc_struct)) r23 { signed char :0; char :0; __attribute__((packed)) signed char :0; __attribute__((aligned(16))) int b3:28; int m4; char m5; char z; };
union r24 { signed char b0:4; int m1; int b2:30; char z; };
struct r25 { int m0; _Bool b1:1; int m2; long long b3:32; long :0; char z; };
struct __attribute__((packed)) r26 { unsigned short :12; unsigned char :4; unsigned short :16; struct __attribute__((packed)) __attribute__((ms_struct)) { char m0; long m1; unsigned long :0; _Bool :1; _Bool :0; char z; } m3; char z; };
struct r27 { unsigned long :0; _Bool :0; char z; };
struct r28 { signed char b0:7; unsigned b1:1; long :20; long b3:31; struct { char m0; long long :1; char z; } m4; char z; };
union __attribute__((packed)) __attribute__((ms_struct)) r29 { int m0; unsigned short :15; unsigned char :0; unsigned char :1; char z; };
struct r30 { long m0; __attribute__((aligned(2))) int :5; char m2; short m3; char z; };
struct r31 { char m0[3]; char z; };
union r32 { signed char :6; char z; };
struct r33 { long long :49; char z; };
struct r34 { _Bool :1; long m1; char z; };
struct r35 { struct __attribute__((packed)) { struct __attribute__((gcc_struct)) { signed char b0:1; long m1; unsigned long b2:3; char z; } m0; short b1:1; unsigned short :0; unsigned char :1; _Bool :1; __attribute__((packed)) _Bool b5:1; char z; } m0; char m1[3]; char m2[3]; short :0; _Bool :0; char z; };
struct r36 { union { unsigned short b0:16; unsigned short :0; _Bool b2:1; unsigned short b3:4; unsigned long b4:30; __attribute__((aligned(16))) long long :0; char z; } m0; char z; };
struct __attribute__((ms_struct)) r37 { long :0; long long :46; char :7; char z; };
struct r38 { short :8; int m1; __attribute__((packed)) long long :1; char z; };
struct __attribute__((ms_struct)) r39 { int b0:1; char :0; long :1; unsigned short b3:7; char z; };
struct __attribute__((packed)) __attribute__((gcc_struct)) r40 { unsigned short b0:16; int :1; char :0; __attribute__((packed)) unsigned :7; char z; };
struct r41 { int m0; char z; };
struct r42 { long long b0:24; __attribute__((aligned(8))) short b1:4; char m2; unsigned b3:32; char z; };
struct __attribute__((gcc_struct)) r43 { _Bool b0:1; __attribute__((packed)) unsigned char b1:5; __attribute__((aligned(2))) unsigned char b2:7; long b3:32; long m4; double m5; char z; };
#pragma pack(1)
struct r44 { char m0; int m1; int :0; struct { int :12; int m1; unsigned long b2:1; struct __attribute__((ms_struct)) { char m0; long b1:27; _Bool :0; char z; } m3; char z; } m3; long m4; char z; };
#pragma pack()
struct __attribute__((ms_struct)) r45 { unsigned char :8; int m1; char z; };
struct __attribute__((gcc_struct)) r46 { char :7; char m1; char z; };
#pragma pack(2)
struct r47 { long m0; char z; };
#pragma pack()
struct r48 { _Bool :1; char z; };
struct r49 { unsigned :0; long b1:16; char m2; __attribute__((packed)) unsigned char :0; double m4; char z; };
struct __attribute__((ms_struct)) r50 { _Bool :0; _Bool b1:1; unsigned :31; char m3; char z; };
union r51 { long b0:19; char z; };
struct r52 { struct { short b0:15; __attribute__((aligned(16))) char :0; int m2; struct { double m0; char m1[3]; long :0; unsigned char :2; __attribute__((packed)) unsigned short b4:8; char z; } m3; short :12; char z; } m0; short m1; short :0; short m3; char z; };
#pragma pack(4)
struct r53 { signed char b0:1; __attribute__((aligned(4))) unsigned short b1:1; char z; };
#pragma pack()
struct r54 { int :0; long b1:1; unsigned long b2:14; __attribute__((aligned(2))) unsigned char :7; short m4; char m5[3]; char z; };
struct r55 { long long b0:63; __attribute__((aligned(1))) int :23; unsigned long b2:27; char z; };
struct r56 { long :30; unsigned long :1; unsigned long b2:1; unsigned short b3:8; __attribute__((aligned(1))) unsigned char b4:4; char z; };
union r57 { unsigned short b0:15; __attribute__((aligned(4))) unsigned short :16; _Bool :1; char z; };
struct __attribute__((gcc_struct)) r58 { signed char :6; _Bool :1; unsigned short b2:16; int m3; unsigned short b4:16; char z; };
struct r59 { long long :63; __attribute__((aligned(16))) short :0; long b2:1; char z; };
#pragma pack(1)
struct __attribute__((ms_struct)) r60 { int m0; char z; };
#pragma pack()
union __attribute__((packed)) __attribute__((ms_struct)) r61 { char m0[3]; _Bool :1; __attribute__((aligned(2))) unsigned short :0; char z; };
union __attribute__((gcc_struct)) r62 { int m0; char z; };
union __attribute__((ms_struct)) r63 { int m0; char m1; __attribute__((aligned(1))) _Bool :0; signed char b3:8; _Bool b4:1; long long b5:48; char z; };
struct r64 { _Bool :1; unsigned short b1:1; short m2; struct { long m0; unsigned char :0; struct { long :16; char z; } m2; short m3; char b4:3; unsigned short b5:16; char z; } m3; long m4; char z; };
#pragma pack(2)
struct r65 { int m0; char z; };
#pragma pack()
struct __attribute__((gcc_struct)) r66 { _Bool :0; short m1; int m2; long b3:27; int m4; char m5; char z; };
struct r67 { int m0; char z; };
struct __attribute__((packed)) __attribute__((ms_struct)) r68 { long long :1; char z; };
struct r69 { char m0; unsigned :0; unsigned long :19; __attribute__((aligned(4))) int b3:16; int m4; char z; };
struct r70 { char b0:8; short b1:16; short m2; struct { _Bool :1; double m1; double m2; char m3[3]; unsigned long :1; char z; } m3; char z; };
union r71 { unsigned long :0; struct { unsigned short :0; char z; } m1; unsigned long :0; unsigned long b3:32; unsigned short :0; unsigned long :0; char z; };
struct r72 { _Bool :0; struct { unsigned b0:31; signed char :0; char z; } m1; unsigned long :0; char z; };
struct r73 { char m0; long long b1:63; signed char b2:8; unsigned char :4; unsigned short :0; char z; };
struct r74 { int :0; char z; };
struct r75 { short b0:12; unsigned :0; struct { struct { int :13; char :0; unsigned short :13; char z; } m0; unsigned short b1:16; unsigned short b2:7; int m3; char m4; signed char :2; char z; } m2; char z; };
struct r76 { long b0:13; unsigned char :7; __attribute__((aligned(2))) long long :0; double m3; unsigned :32; int m5; char z; };
struct r77 { long :0; __attribute__((aligned(16))) char b1:4; signed char :5; long long b3:1; char z; };
struct r78 { short m0; char m1; char z; };
struct r79 { char m0[3]; char z; };
#pragma pack(2)
struct __attribute__((ms_struct)) r80 { __attribute__((packed)) unsigned short b0:10; long :0; double m2; short m3; __attribute__((aligned(1))) unsigned short b4:1; unsigned long b5:16; char z; };
#pragma pack()
struct r81 { char m0[3]; unsigned short :0; signed char :0; unsigned long b3:31; char z; };
union __attribute__((ms_struct)) r82 { short :15; struct { unsigned :31; long long b1:50; short m2; char z; } m1; signed char :4; unsigned char :0; unsigned long b4:23; unsigned long :29; char z; };
union __attribute__((gcc_struct)) r83 { unsigned long b0:28; char :0; char m2[3]; struct __attribute__((ms_struct)) { unsigned long b0:31; char z; } m3; short :0; char z; };
struct __attribute__((ms_struct)) r84 { double m0; int :26; _Bool :0; struct { signed char b0:8; struct { long long :0; char :4; char z; } m1; long :0; int m3; unsigned long :27; long m5; char z; } m3; unsigned char :0; _Bool :1; char z; };
struct r85 { long long b0:64; char m1; char m2; char z; };
struct __attribute__((packed)) r86 { long b0:31; __attribute__((packed)) char :0; char z; };
struct __attribute__((packed)) r87 { char m0; char z; };
struct __attribute__((packed)) r88 { unsigned char :5; long long :27; struct __attribute__((packed)) { unsigned char b0:2; unsigned long b1:16; char m2; short b3:9; char m4; signed char :8; char z; } m2; char z; };
struct __attribute__((packed)) __attribute__((gcc_struct)) r89 { short b0:8; __attribute__((aligned(1))) long long b1:56; char z; };
union __attribute__((ms_struct)) r90 { unsigned char :0; __attribute__((packed)) unsigned b1:31; char z; };
#pragma pack(1)
struct r91 { char m0; unsigned short b1:15; signed char :4; char z; };
#pragma pack()
struct __attribute__((gcc_struct)) r92 { long m0; __attribute__((packed)) unsigned long :31; long m2; long :0; char z; };
struct r93 { char m0[3]; __attribute__((packed)) unsigned char :0; __attribute__((packed)) short :0; char z; };
struct r94 { __attribute__((packed)) long long b0:51; long :27; int :31; char m3[3]; unsigned short :8; char z; };
union r95 { long :1; unsigned short :0; char z; };
struct __attribute__((gcc_struct)) r96 { char m0; char z; };
struct __attribute__((gcc_struct)) r97 { long m0; long long :57; signed char b2:7; int m3; struct { unsigned short :0; char z; } m4; char :0; char z; };
struct __attribute__((ms_struct)) r98 { _Bool b0:1; char z; };
struct r99 { __attribute__((aligned(8))) unsigned :0; long m1; char m2[3]; long b3:11; unsigned b4:24; char z; };
struct __attribute__((ms_struct)) r100 { __attribute__((packed)) int :31; short m1; char m2; char z; };
union r101 { char m0; char z; };
struct r102 { int m0; long long :0; int b2:32; __attribute__((aligned(16))) unsigned short :12; char z; };
struct r103 { short m0; _Bool :1; double m2; long m3; __attribute__((packed)) unsigned short b4:1; long m5; char z; };
struct r104 { signed char :0; __attribute__((aligned(1))) unsigned b1:5; long m2; long b3:32; char z; };
union __attribute__((gcc_struct)) r105 { char :6; __attribute__((packed)) char b1:7; char z; };
struct r106 { double m0; long long :12; char b2:7; char :1; char m4[3]; short :15; char z; };
struct __attribute__((ms_struct)) r107 { long :8; int :16; double m2; int :1; char z; };
struct __attribute__((ms_struct)) r108 { char m0; char m1; char z; };
struct __attribute__((packed)) __attribute__((ms_struct)) r109 { long m0; unsigned long :14; unsigned char :7; char z; };
struct r110 { unsigned long b0:16; char z; };
struct r111 { signed char b0:3; char :8; char m2; char z; };
struct r112 { unsigned long b0:32; __attribute__((packed)) int b1:28; char z; };
struct r113 { short :15; int m1; char z; };
#pragma pack(1)
struct r114 { _Bool b0:1; short m1; int m2; __attribute__((aligned(2))) unsigned long :1; short m4; char z; };
#pragma pack()
#pragma pack(4)
struct r115 { char m0; unsigned short :16; char z; };
#pragma pack()
struct __attribute__((gcc_struct)) r116 { long m0; long m1; short b2:3; long b3:1; char m4[3]; char z; };
struct r117 { long long :63; char z; };
#pragma pack(2)
struct r118 { union { char m0[3]; unsigned long :1; union { __attribute__((aligned(16))) unsigned b0:24; __attribute__((aligned(1))) char :1; unsigned short :0; _Bool :0; double m4; double m5; char z; } m2; char z; } m0; _Bool b1:1; long :7; unsigned short b3:15; double m4; char z; };
#pragma pack()
struct __attribute__((gcc_struct)) r119 { __attribute__((packed)) int b0:13; char z; };
struct r120 { struct __attribute__((packed)) __attribute__((gcc_struct)) { char m0; long b1:31; char m2[3]; signed char b3:8; _Bool :0; char z; } m0; unsigned char b1:4; long :32; _Bool :1; char z; };
struct r121 { char b0:1; unsigned long b1:1; char z; };
struct r122 { unsigned short b0:1; __attribute__((packed)) unsigned b1:22; __attribute__((aligned(4))) _Bool :1; char z; };
struct r123 { unsigned short :15; char m1; double m2; int m3; char z; };
struct __attribute__((gcc_struct)) r124 { _Bool :0; char z; };
union r125 { unsigned char b0:4; __attribute__((aligned(4))) unsigned char b1:7; char :2; char z; };
struct __attribute__((packed)) __attribute__((ms_struct)) r126 { __attribute__((packed)) int b0:16; double m1; short m2; unsigned char :0; unsigned short :11; char z; };
struct r127 { signed char b0:6; __attribute__((packed)) int :31; char z; };
struct r128 { unsigned short :0; unsigned char :4; __attribute__((packed)) long b2:1; short b3:6; char z; };
struct __attribute__((gcc_struct)) r129 { char b0:4; __attribute__((packed)) long long :0; char z; };
struct __attribute__((gcc_struct)) r130 { unsigned char b0:8; char z; };
struct __attribute__((gcc_struct)) r131 { char :0; short m1; long long :64; unsigned long b3:15; char z; };
struct __attribute__((packed)) __attribute__((gcc_struct)) r132 { long long :63; char z; };
#pragma pack(4)
struct r133 { struct { unsigned short :0; char z; } m0; char :4; __attribute__((packed)) _Bool :1; __attribute__((aligned(16))) unsigned long b3:32; signed char b4:3; __attribute__((aligned(1))) unsigned short b5:8; char z; };
#pragma pack()
struct r134 { short m0; unsigned :9; char m2[3]; char z; };
struct r135 { int b0:32; signed char :0; char z; };
struct __attribute__((gcc_struct)) r136 { int :0; unsigned short b1:8; __attribute__((aligned(8))) char :0; double m3; double m4; unsigned long b5:14; char z; };
struct r137 { char m0[3]; int m1; long :32; char z; };
struct __attribute__((gcc_struct)) r138 { long m0; signed char b1:8; struct __attribute__((gcc_struct)) { __attribute__((packed)) unsigned :0; int :8; char m2[3]; char z; } m2; struct __attribute__((packed)) { long long b0:63; char z; } m3; int m4; char z; };
struct r139 { __attribute__((aligned(4))) long b0:16; double m1; char z; };
union r140 { __attribute__((aligned(16))) long :0; __attribute__((packed)) char b1:8; int m2; unsigned char b3:4; unsigned :32; char z; };
struct r141 { double m0; __attribute__((packed)) signed char :0; signed char :5; long b3:31; int m4; unsigned long :32; char z; };
struct r142 { _Bool :0; unsigned short b1:3; double m2; long long :1; char :0; __attribute__((packed)) long long b5:38; char z; };
struct r143 { short b0:8; __attribute__((aligned(4))) int b1:16; char z; };
struct r144 { unsigned short :0; char m1; char z; };
struct __attribute__((gcc_struct)) r145 { _Bool b0:1; short :9; signed char b2:2; double m3; union { struct { int m0; __attribute__((packed)) unsigned short :0; __attribute__((packed)) int :16; char z; } m0; char z; } m4; char z; };
#pragma pack(4)
struct __attribute__((packed)) r146 { char b0:8; char :1; __attribute__((packed)) unsigned b2:20; double m3; char z; };
#pragma pack()
struct __attribute__((ms_struct)) r147 { int :1; char z; };
#pragma pack(2)
union r148 { _Bool :0; char z; };
#pragma pack()
#pragma pack(4)
struct r149 { long :1; __attribute__((aligned(4))) long long b1:18; _Bool :0; signed char :8; char z; };
#pragma pack()
struct r150 { short m0; _Bool b1:1; unsigned b2:3; long long :32; char z; };
struct r151 { signed char :0; unsigned char :0; struct __attribute__((ms_struct)) { char m0; unsigned short :0; long m2; __attribute__((aligned(2))) unsigned long b3:12; char z; } m2; char b3:7; int m4; char m5; char z; };
union __attribute__((gcc_struct)) r152 { unsigned long :0; long long :20; signed char :0; char m3; short m4; short :1; char z; };
struct __attribute__((packed)) r153 { signed char :4; unsigned :0; _Bool :1; unsigned short :0; char z; };
struct r154 { unsigned :28; char m1[3]; signed char :6; long long b3:64; char z; };
struct r155 { _Bool b0:1; char z; };
#pragma pack(4)
struct r156 { __attribute__((packed)) long long b0:28; short m1; __attribute__((aligned(16))) int :0; unsigned long :32; char z; };
#pragma pack()
struct __attribute__((gcc_struct)) r157 { char m0[3]; char :8; _Bool :0; char z; };
union r158 { unsigned char :0; unsigned b1:1; char m2[3]; char z; };
struct r159 { short :0; char z; };
union __attribute__((gcc_struct)) r160 { char :0; double m1; unsigned char b2:7; char z; };
struct r161 { struct __attribute__((ms_struct)) { _Bool :1; char z; } m0; __attribute__((aligned(4))) unsigned char :0; unsigned short b2:1; unsigned long b3:9; __attribute__((packed)) short b4:15; char z; };
struct r162 { __attribute__((packed)) unsigned char :3; unsigned short b1:8; double m2; signed char b3:7; char m4[3]; short m5; char z; };
struct __attribute__((packed)) r163 { double m0; unsigned :9; long m2; char z; };
struct __attribute__((ms_struct)) r164 { char m0[3]; struct { unsigned short :8; double m1; __attribute__((aligned(4))) unsigned long b2:16; char z; } m1; char z; };
struct __attribute__((ms_struct)) r165 { unsigned :0; char z; };
struct __attribute__((ms_struct)) r166 { struct { unsigned long b0:1; __attribute__((packed)) signed char b1:3; __attribute__((packed)) unsigned b2:9; unsigned :31; signed char b4:2; char z; } m0; int b1:32; signed char :1; char z; };
struct __attribute__((gcc_struct)) r167 { int b0:25; signed char :8; short m2; char z; };
union r168 { unsigned long :27; char b1:7; char z; };
union __attribute__((ms_struct)) r169 { _Bool :0; unsigned :0; char z; };
struct r170 { unsigned short :15; char z; };
struct r171 { signed char b0:1; long :16; __attribute__((aligned(2))) _Bool :1; short m3; signed char :1; char z; };
union r172 { _Bool b0:1; short m1; unsigned long :19; signed char :5; char z; };
struct __attribute__((gcc_struct)) r173 { unsigned short :0; char m1; double m2; long m3; char z; };
struct __attribute__((ms_struct)) r174 { short m0; char :0; long :1; long :0; signed char b4:2; char z; };
struct __attribute__((ms_struct)) r175 { int m0; char z; };
struct r176 { unsigned long :0; unsigned char :4; short m2; char m3; long :0; long :32; char z; };
struct r177 { int :0; char z; };
struct r178 { double m0; char z; };
struct r179 { struct { char :6; int m1; char z; } m0; unsigned short :0; _Bool b2:1; struct __attribute__((gcc_struct)) { unsigned char b0:7; unsigned long b1:25; char z; } m3; long :0; char z; };
struct __attribute__((gcc_struct)) r180 { long :0; char z; };
struct r181 { int m0; unsigned long :21; _Bool :0; char :7; _Bool :1; char z; };
struct r182 { long m0; double m1; signed char b2:4; short :0; char z; };
struct r183 { char b0:8; short m1; unsigned char :5; char z; };
struct r184 { __attribute__((packed)) int :1; _Bool b1:1; long long :1; signed char :8; __attribute__((aligned(4))) unsigned long b4:5; char z; };
struct __attribute__((packed)) __attribute__((gcc_struct)) r185 { char :0; char z; };
struct __attribute__((ms_struct)) r186 { unsigned long :0; char m1; int :1; unsigned :0; int m4; char :1; char z; };
struct __attribute__((packed)) r187 { char m0[3]; short :0; char z; };
struct r188 { long long :0; char z; };
struct r189 { __attribute__((aligned(16))) int b0:5; unsigned short :3; struct __attribute__((ms_struct)) { int m0; unsigned long b1:21; char m2[3]; unsigned char :0; _Bool :0; char z; } m2; char z; };
struct r190 { char b0:3; unsigned char :2; char z; };
struct __attribute__((packed)) r191 { long m0; double m1; short m2; char z; };
struct r192 { int :17; int b1:29; char z; };
struct r193 { long b0:16; _Bool b1:1; unsigned short :3; unsigned short :0; char z; };
struct r194 { long m0; char z; };
struct __attribute__((gcc_struct)) r195 { unsigned :0; int m1; long long b2:37; char z; };
struct __attribute__((gcc_struct)) r196 { struct { unsigned char :0; char z; } m0; short b1:13; _Bool b2:1; short m3; int :24; _Bool b5:1; char z; };
union __attribute__((gcc_struct)) r197 { double m0; char m1; struct { __attribute__((packed)) long :0; struct __attribute__((gcc_struct)) { short :1; __attribute__((packed)) unsigned :32; unsigned short b2:1; short b3:16; long :31; char z; } m1; short b2:14; double m3; unsigned char b4:4; char z; } m2; long long b3:64; char z; };
struct __attribute__((packed)) r198 { unsigned char :1; char :0; unsigned b2:15; char m3; double m4; char z; };
struct r199 { unsigned char b0:1; char z; };
struct r200 { char m0; struct __attribute__((packed)) { double m0; char z; } m1; short :1; unsigned short :0; int :0; char z; };
struct r201 { char m0[3]; __attribute__((packed)) unsigned b1:31; struct { int m0; long :0; long long b2:1; short :0; char z; } m2; unsigned char b3:8; unsigned short b4:15; int :20; char z; };
struct r202 { char m0; unsigned short :6; char z; };
#pragma pack(1)
struct __attribute__((packed)) r203 { long m0; signed char :7; __attribute__((aligned(16))) int b2:24; int :0; unsigned char :0; char z; };
#pragma pack()
union r204 { long m0; double m1; __attribute__((packed)) unsigned char b2:1; short m3; unsigned b4:1; short m5; char z; };
struct __attribute__((packed)) __attribute__((gcc_struct)) r205 { char :8; short :14; signed char b2:3; long m3; int :14; char z; };
struct r206 { unsigned short b0:15; char z; };
struct __attribute__((gcc_struct)) r207 { short b0:16; char z; };
union __attribute__((packed)) r208 { double m0; __attribute__((aligned(16))) unsigned long :0; unsigned b2:31; long long b3:1; char :0; char m5; char z; };
struct r209 { unsigned long :0; char z; };
union __attribute__((gcc_struct)) r210 { unsigned long :1; unsigned long :31; char :4; unsigned short b3:3; signed char :0; char z; };
struct r211 { long m0; struct __attribute__((packed)) { int :32; char z; } m1; char z; };
struct __attribute__((ms_struct)) r212 { char m0[3]; unsigned short :5; _Bool b2:1; int m3; char z; };
struct __attribute__((gcc_struct)) r213 { _Bool :0; double m1; struct __attribute__((ms_struct)) { char m0; short :1; __attribute__((packed)) _Bool :1; long :0; char z; } m2; short :0; long long :32; char z; };
struct r214 { _Bool :0; char z; };
struct r215 { __attribute__((aligned(1))) int b0:1; unsigned long :0; char z; };
struct __attribute__((packed)) __attribute__((ms_struct)) r216 { __attribute__((packed)) short b0:1; long m1; short m2; long long b3:49; char z; };
union __attribute__((packed)) r217 { struct { short m0; char z; } m0; char z; };
struct r218 { long :32; char z; };
struct __attribute__((gcc_struct)) r219 { long b0:13; int m1; int m2; long b3:31; char z; };
#pragma pack(4)
struct r220 { short m0; unsigned char b1:1; char z; };
#pragma pack()
struct r221 { char m0[3]; char z; };
struct r222 { struct { signed char :6; int m1; char m2; __attribute__((packed)) long long :64; __attribute__((packed)) long b4:32; char m5; char z; } m0; char m1; int :31; char z; };
struct __attribute__((ms_struct)) r223 { int :0; char z; };
union __attribute__((ms_struct)) r224 { long long :0; char z; };
struct r225 { unsigned short b0:8; signed char :7; __attribute__((aligned(16))) long b2:31; char m3; short m4; char z; };
struct __attribute__((ms_struct)) r226 { char m0[3]; int :15; long b2:31; char z; };
struct r227 { char b0:8; unsigned :25; long long :22; double m3; char b4:8; char z; };
union __attribute__((packed)) r228 { char m0; short m1; __attribute__((aligned(16))) unsigned b2:16; struct { unsigned char :4; signed char :5; short m2; __attribute__((aligned(1))) unsigned b3:29; short :16; int :0; char z; } m3; char z; };
struct __attribute__((ms_struct)) r229 { int m0; char z; };
struct r230 { long long :53; long :1; char z; };
struct __attribute__((ms_struct)) r231 { int b0:31; __attribute__((packed)) long b1:31; char z; };
struct r232 { signed char b0:1; short b1:9; char z; };
struct r233 { int :31; char z; };
struct __attribute__((gcc_struct)) r234 { unsigned :3; char z; };
struct __attribute__((ms_struct)) r235 { double m0; long :0; char z; };
struct r236 { unsigned short :0; unsigned short b1:8; char z; };
struct __attribute__((packed)) r237 { char m0; short m1; int :29; char z; };
struct r238 { char m0; __attribute__((packed)) int b1:32; long m2; union { int m0; unsigned short b1:13; unsigned char :8; int :0; long :32; char z; } m3; unsigned long b4:32; long :0; char z; };
union __attribute__((gcc_struct)) r239 { short :0; signed char :1; long :10; unsigned long b3:16; char m4[3]; char m5; char z; };
struct r240 { int m0; short :0; short m2; int :21; unsigned short :0; double m5; char z; };
union __attribute__((ms_struct)) r241 { double m0; char :7; int :31; char m3[3]; char b4:7; char z; };
struct r242 { int m0; char z; };
struct r243 { char m0; long m1; unsigned long :16; int :0; char z; };
struct r244 { signed char :0; short :1; char b2:4; unsigned short :12; double m4; short m5; char z; };
struct __attribute__((gcc_struct)) r245 { struct __attribute__((packed)) { char m0; __attribute__((aligned(4))) char b1:1; _Bool b2:1; unsigned short :0; short b4:15; char z; } m0; long m1; long :0; char m3[3]; unsigned char :0; short :1; char z; };
struct r246 { char :0; signed char b1:4; long long :0; __attribute__((aligned(1))) long :0; char z; };
struct r247 { signed char :8; _Bool :0; unsigned char b2:8; long long b3:57; double m4; char z; };
union __attribute__((ms_struct)) r248 { __attribute__((packed)) long b0:31; int m1; signed char :0; int m3; unsigned short b4:16; char z; };
struct r249 { unsigned long :0; unsigned short :15; __attribute__((packed)) unsigned :26; int m3; double m4; unsigned long :22; char z; };
struct __attribute__((packed)) __attribute__((gcc_struct)) r250 { unsigned long :0; struct { _Bool b0:1; long long :63; long m2; char :4; char m4; short m5; char z; } m1; short m2; unsigned :0; unsigned short :15; int m5; char z; };
struct __attribute__((gcc_struct)) r251 { unsigned long :29; __attribute__((packed)) long b1:13; _Bool :0; char z; };
struct r252 { unsigned char :0; char z; };
struct r253 { long long b0:43; unsigned char :4; int :11; char b3:7; char z; };
struct r254 { unsigned char b0:4; char b1:4; __attribute__((aligned(4))) _Bool b2:1; char :1; double m4; short m5; char z; };
#pragma pack(2)
struct __attribute__((packed)) r255 { _Bool :0; char :6; struct __attribute__((gcc_struct)) { char m0; unsigned b1:6; char z; } m2; __attribute__((aligned(8))) signed char b3:4; short :1; char m5[3]; char z; };
#pragma pack()
struct __attribute__((gcc_struct)) r256 { int :2; char z; };
union __attribute__((ms_struct)) r257 { char m0; long long :30; char z; };
struct __attribute__((ms_struct)) r258 { _Bool b0:1; char z; };
struct r259 { short m0; _Bool b1:1; char :0; char z; };
struct __attribute__((gcc_struct)) r260 { unsigned long :16; unsigned b1:31; signed char :4; long :28; long m4; char z; };
struct __attribute__((packed)) r261 { unsigned b0:22; char z; };
struct r262 { unsigned :0; short m1; unsigned b2:2; unsigned short b3:15; signed char :3; char z; };
struct __attribute__((ms_struct)) r263 { long :0; unsigned long b1:20; char z; };
struct r264 { __attribute__((aligned(8))) short :0; double m1; char z; };
union __attribute__((gcc_struct)) r265 { char m0; unsigned short :15; long long :32; char m3; short m4; unsigned :0; char z; };
struct r266 { unsigned char :0; __attribute__((packed)) long long b1:63; unsigned short :0; char z; };
struct r267 { int :31; int m1; char z; };
struct __attribute__((packed)) __attribute__((ms_struct)) r268 { char b0:8; short :0; __attribute__((packed)) int :1; _Bool :0; char z; };
struct __attribute__((packed)) r269 { char b0:7; char z; };
union __attribute__((gcc_struct)) r270 { unsigned char :5; unsigned b1:1; signed char b2:8; unsigned short :0; char z; };
struct __attribute__((gcc_struct)) r271 { unsigned :0; __attribute__((packed)) signed char :4; __attribute__((packed)) unsigned long :0; char z; };
struct r272 { double m0; _Bool :1; double m2; long long :0; char z; };
struct r273 { long :6; int m1; double m2; char z; };
struct r274 { struct { unsigned long :0; double m1; char z; } m0; long b1:29; _Bool b2:1; char z; };
struct __attribute__((gcc_struct)) r275 { long long :0; int b1:10; char z; };
struct r276 { _Bool :0; short m1; __attribute__((packed)) char :1; unsigned long b3:16; long m4; char z; };
struct r277 { __attribute__((aligned(4))) _Bool :0; char m1; struct { signed char :0; int m1; __attribute__((packed)) int b2:31; struct { short m0; char m1; double m2; int :11; unsigned long :0; char z; } m3; unsigned short b4:8; long long :0; char z; } m2; struct { unsigned short :15; char z; } m3; char z; };
struct r278 { _Bool b0:1; char z; };
struct r279 { unsigned :32; long m1; char z; };
#pragma pack(4)
struct __attribute__((packed)) __attribute__((gcc_struct)) r280 { short :15; unsigned b1:14; char z; };
#pragma pack()
union r281 { char m0; _Bool :0; char z; };
struct r282 { short m0; short m1; char :0; __attribute__((aligned(4))) int :0; long long b4:27; char z; };
#pragma pack(1)
struct r283 { short :15; double m1; struct __attribute__((packed)) __attribute__((ms_struct)) { long b0:31; signed char b1:4; char z; } m2; __attribute__((aligned(1))) char :0; char z; };
#pragma pack()
struct r284 { short m0; double m1; __attribute__((packed)) unsigned :16; char z; };
union r285 { int m0; char z; };
union r286 { short :10; signed char b1:2; unsigned long :1; long m3; char m4; char z; };
struct r287 { unsigned char :4; long long :12; char z; };
struct __attribute__((packed)) r288 { long :16; int :0; char z; };
struct __attribute__((gcc_struct)) r289 { char m0; short m1; long m2; struct { char :8; double m1; char z; } m3; char z; };
union r290 { unsigned long b0:32; short m1; unsigned short b2:15; char z; };
struct r291 { short m0; char z; };
struct r292 { _Bool b0:1; __attribute__((aligned(2))) unsigned b1:1; char :7; __attribute__((aligned(4))) _Bool :0; char z; };
struct r293 { char :0; _Bool :1; double m2; char z; };
struct r294 { long m0; short b1:12; long :0; long long b3:30; __attribute__((aligned(8))) long long b4:63; char z; };
struct r295 { short :8; double m1; char z; };
struct __attribute__((ms_struct)) r296 { int m0; unsigned char :5; unsigned short b2:5; __attribute__((packed)) unsigned b3:15; long m4; char z; };
struct __attribute__((ms_struct)) r297 { signed char b0:5; unsigned char b1:8; short m2; char z; };
struct r298 { long long :32; long long b1:7; unsigned char :0; struct __attribute__((ms_struct)) { unsigned :1; unsigned char b1:5; __attribute__((packed)) char :0; long long b3:32; _Bool :1; char z; } m3; char z; };
struct __attribute__((ms_struct)) r299 { short b0:11; int m1; char z; };
