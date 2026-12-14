struct r0 { long m0; int b1:6; char :4; char z; };
union __attribute__((packed)) r1 { long m0; int :14; struct { int :6; int m1; long b2:54; char z; } m2; long m3; long :0; char z; };
struct r2 { unsigned short b0:16; __attribute__((aligned(16))) unsigned :30; unsigned char :0; long b3:63; __attribute__((aligned(16))) long long :64; long :0; char z; };
struct r3 { char :7; long long :63; __attribute__((aligned(1))) short b2:16; char z; };
struct r4 { int m0; short m1; short m2; long long b3:58; struct { double m0; __attribute__((packed)) _Bool b1:1; double m2; char z; } m4; char z; };
struct r5 { _Bool b0:1; __attribute__((aligned(4))) unsigned short b1:13; char m2; struct { __attribute__((aligned(1))) int :0; _Bool :1; long :0; char z; } m3; char z; };
struct r6 { __attribute__((aligned(16))) int :16; char z; };
union r7 { unsigned long b0:43; long b1:64; char m2; char z; };
#pragma pack(1)
struct r8 { unsigned long b0:1; unsigned long b1:62; char m2; char z; };
#pragma pack()
struct r9 { struct { char m0[3]; char m1; unsigned short :3; char :0; char z; } m0; char b1:7; char z; };
struct __attribute__((packed)) r10 { long b0:37; int m1; char m2; short b3:10; char z; };
struct r11 { char m0[3]; char z; };
struct r12 { short :0; int m1; long m2; char m3[3]; char z; };
struct r13 { short m0; struct { char m0; __attribute__((packed)) unsigned long b1:11; char m2[3]; char z; } m1; signed char :0; char z; };
struct r14 { unsigned short :16; unsigned short b1:16; __attribute__((aligned(4))) unsigned char :8; long long b3:26; long long :0; char z; };
struct r15 { __attribute__((packed)) int :10; unsigned long b1:64; int m2; __attribute__((packed)) int :0; long b4:56; char z; };
struct r16 { long :35; long long b1:20; int m2; unsigned short :16; long :0; char b5:4; char z; };
struct __attribute__((packed)) r17 { long long b0:64; char z; };
struct r18 { short m0; int b1:27; unsigned :7; short b3:16; char b4:3; short :1; char z; };
struct r19 { _Bool :1; char m1[3]; long b2:64; unsigned long b3:55; char z; };
#pragma pack(2)
struct r20 { long long :0; char m1; long long :64; long :64; long long :1; char z; };
#pragma pack()
struct r21 { signed char b0:8; double m1; long long :50; unsigned long :1; struct { char :0; struct __attribute__((packed)) { unsigned char b0:6; __attribute__((aligned(16))) _Bool :1; long :21; unsigned short b3:7; char m4[3]; char z; } m1; char z; } m4; struct { double m0; char m1[3]; int :15; char m3[3]; unsigned char :4; unsigned :16; char z; } m5; char z; };
union r22 { __attribute__((aligned(2))) unsigned char :7; long b1:56; signed char :0; short m3; char z; };
struct r23 { double m0; long m1; __attribute__((aligned(1))) _Bool :0; unsigned short :9; char z; };
struct r24 { long long b0:63; char z; };
struct __attribute__((packed)) r25 { unsigned char b0:1; char z; };
union r26 { int b0:1; char m1[3]; char z; };
struct r27 { char :8; long long :1; char m2; short m3; char :0; __attribute__((packed)) signed char :0; char z; };
struct r28 { char m0[3]; int m1; __attribute__((aligned(4))) signed char b2:4; long m3; char z; };
struct r29 { long b0:1; unsigned :32; unsigned long b2:3; int m3; char z; };
struct r30 { char b0:8; double m1; char z; };
struct r31 { struct { int m0; unsigned short :12; unsigned char :4; unsigned short :16; struct __attribute__((packed)) { unsigned long :0; char b1:8; char m2[3]; char z; } m4; char z; } m0; signed char :3; char z; };
#pragma pack(2)
struct r32 { short m0; _Bool b1:1; __attribute__((packed)) signed char b2:4; char z; };
#pragma pack()
struct __attribute__((packed)) r33 { unsigned long :0; int m1; long long :0; unsigned short :9; int b4:19; char z; };
struct r34 { int :2; long long :0; unsigned :1; char z; };
struct r35 { char :4; int b1:31; char z; };
struct r36 { __attribute__((aligned(2))) int :5; char m1; short m2; __attribute__((packed)) signed char b3:8; char z; };
union r37 { struct { long long :64; char z; } m0; double m1; _Bool :0; long long b3:32; char z; };
struct r38 { double m0; long :32; unsigned long :32; struct { unsigned :0; char z; } m3; int :1; char z; };
struct r39 { short b0:16; _Bool :1; char z; };
union r40 { long long b0:27; short m1; __attribute__((packed)) _Bool b2:1; char m3[3]; char m4[3]; char z; };
struct r41 { unsigned long :64; char z; };
struct r42 { int m0; char z; };
struct r43 { unsigned short b0:16; unsigned short :0; _Bool b2:1; unsigned short b3:4; unsigned long b4:60; __attribute__((aligned(16))) long long :0; char z; };
struct r44 { short :15; signed char :8; unsigned long b2:1; char z; };
struct r45 { unsigned short b0:1; signed char :2; char :0; long :12; char z; };
struct r46 { signed char :0; signed char b1:7; long long :32; char m3[3]; unsigned char :0; char z; };
struct r47 { int :1; char z; };
struct r48 { long :64; char m1[3]; short m2; char z; };
struct r49 { short m0; struct { unsigned b0:32; long b1:32; signed char b2:1; short :4; long m4; _Bool b5:1; char z; } m1; __attribute__((packed)) unsigned char b2:5; __attribute__((aligned(2))) unsigned char b3:7; long b4:64; long m5; char z; };
struct r50 { long m0; char m1[3]; char m2; int m3; int :0; char z; };
struct r51 { long b0:32; short m1; int m2; unsigned long b3:1; struct { short :0; long m1; char z; } m4; char z; };
struct r52 { _Bool :0; long m1; long long b2:63; long m3; char z; };
struct r53 { struct { long m0; signed char b1:1; unsigned long b2:1; unsigned short :0; long m4; _Bool :1; char z; } m0; int :8; _Bool b2:1; short m3; char z; };
struct r54 { long long :1; char m1; char :4; __attribute__((aligned(8))) signed char :8; char z; };
struct r55 { unsigned short :1; __attribute__((aligned(16))) unsigned short b1:14; int m2; unsigned long :63; long long :1; char z; };
struct r56 { struct { short b0:15; __attribute__((aligned(16))) char :0; int m2; struct { signed char b0:8; long :0; char m2[3]; char m3; long :1; char m5; char z; } m3; _Bool b4:1; char z; } m0; signed char :0; unsigned char b2:8; char b3:4; char z; };
struct r57 { __attribute__((packed)) unsigned char :1; unsigned char :0; long :0; char z; };
struct r58 { char m0; unsigned :31; long m2; int m3; char z; };
union r59 { unsigned char b0:7; char z; };
struct r60 { short m0; char z; };
struct r61 { __attribute__((aligned(1))) unsigned :16; unsigned long b1:55; _Bool :1; long b3:57; short b4:8; char z; };
union r62 { long m0; long m1; __attribute__((aligned(1))) long long b2:32; char z; };
union r63 { long m0; int m1; struct { char m0; char z; } m2; struct { double m0; char z; } m3; long m4; _Bool :1; char z; };
struct r64 { long b0:9; short m1; _Bool :1; char z; };
struct __attribute__((packed)) r65 { unsigned b0:32; struct { double m0; char m1[3]; int b2:1; char m3[3]; __attribute__((aligned(16))) short :0; char z; } m1; long b2:1; char m3; __attribute__((aligned(4))) char :0; union __attribute__((packed)) { short b0:15; __attribute__((packed)) char b1:7; char z; } m5; char z; };
struct r66 { _Bool :1; char z; };
union r67 { double m0; int m1; char z; };
#pragma pack(1)
struct r68 { char m0; double m1; signed char b2:3; char :3; unsigned long b4:64; unsigned short b5:3; char z; };
#pragma pack()
struct r69 { unsigned short b0:1; short m1; struct { unsigned char b0:8; _Bool b1:1; long :32; short m3; char b4:3; char z; } m2; char z; };
struct r70 { long long b0:64; char m1[3]; _Bool b2:1; int m3; char :0; char z; };
struct __attribute__((packed)) r71 { long b0:55; int m1; char m2; short m3; unsigned char :0; char z; };
#pragma pack(2)
union r72 { signed char :8; long long :2; __attribute__((packed)) unsigned short b2:1; unsigned long :39; __attribute__((aligned(4))) int b4:16; int m5; char z; };
#pragma pack()
struct r73 { int b0:18; unsigned long b1:1; int m2; char z; };
struct r74 { struct { unsigned :16; double m1; char z; } m0; char m1[3]; unsigned long :1; char b3:8; char z; };
union r75 { long long :38; short m1; char b2:5; char z; };
#pragma pack(1)
struct r76 { long b0:32; unsigned short :16; unsigned :1; _Bool :0; char z; };
#pragma pack()
struct r77 { unsigned long :57; double m1; char m2[3]; unsigned b3:16; char m4[3]; char z; };
struct r78 { short :0; char m1[3]; char z; };
struct r79 { char m0; short b1:14; unsigned long b2:61; short m3; short m4; long long b5:13; char z; };
struct r80 { long m0; short :9; char m2; unsigned :0; char z; };
struct r81 { unsigned short b0:10; long :21; int m2; char :0; long long b4:26; char z; };
struct r82 { char :1; char m1; unsigned short b2:16; struct { unsigned char :2; char z; } m3; long b4:26; unsigned char :7; char z; };
struct r83 { int m0; __attribute__((packed)) _Bool :1; long m2; unsigned char b3:8; long m4; char z; };
#pragma pack(2)
struct r84 { __attribute__((aligned(16))) char b0:4; signed char :5; char z; };
#pragma pack()
struct r85 { long long b0:32; char m1; char z; };
struct r86 { __attribute__((aligned(16))) unsigned long :0; long m1; short :0; unsigned short :0; char z; };
struct __attribute__((packed)) r87 { _Bool :0; char z; };
#pragma pack(1)
struct __attribute__((packed)) r88 { char m0; unsigned long b1:32; int b2:26; unsigned short :0; signed char :0; unsigned long b5:63; char z; };
#pragma pack()
union r89 { char :0; short b1:10; char m2[3]; char z; };
struct r90 { unsigned short :16; long b1:32; unsigned :7; long :17; unsigned b4:31; char z; };
struct r91 { unsigned :32; signed char :1; unsigned :16; char m3; char b4:7; char z; };
struct __attribute__((packed)) r92 { unsigned long b0:63; short :0; int :0; char z; };
#pragma pack(4)
struct r93 { struct { _Bool :0; struct { long :32; int m1; double m2; short m3; long long :0; char :4; char z; } m1; char z; } m0; long :0; int m2; unsigned long :55; char z; };
#pragma pack()
#pragma pack(2)
struct r94 { long m0; long long b1:63; char z; };
#pragma pack()
union r95 { long b0:3; short :9; char z; };
struct r96 { unsigned b0:14; _Bool b1:1; char m2; unsigned long b3:1; struct { _Bool :0; short b1:9; long m2; char z; } m4; char z; };
struct r97 { signed char :0; unsigned long b1:32; char z; };
struct r98 { long long b0:64; char m1[3]; long b2:63; char z; };
struct r99 { int m0; int m1; char m2; char m3; unsigned :0; char z; };
struct __attribute__((packed)) r100 { short m0; char z; };
struct r101 { char :4; char z; };
union r102 { __attribute__((packed)) signed char b0:1; char m1[3]; int :31; char z; };
union r103 { char m0; __attribute__((aligned(8))) unsigned char :4; __attribute__((packed)) long :8; long :0; short :0; char z; };
struct r104 { long m0; double m1; char z; };
struct __attribute__((packed)) r105 { char :6; char z; };
struct r106 { _Bool :1; unsigned long b1:32; _Bool :1; unsigned short :8; signed char :3; short b5:16; char z; };
struct r107 { double m0; long b1:1; unsigned char b2:8; unsigned b3:30; __attribute__((aligned(4))) signed char :0; int m5; char z; };
struct r108 { int m0; short m1; struct { _Bool :0; char z; } m2; char z; };
union r109 { char b0:3; _Bool b1:1; struct __attribute__((packed)) { unsigned char b0:2; unsigned char b1:4; int :1; __attribute__((packed)) long :0; __attribute__((packed)) int :31; short m5; char z; } m2; char m3; char m4; char z; };
struct r110 { char m0; char z; };
struct r111 { signed char b0:1; double m1; unsigned short b2:13; char z; };
struct __attribute__((packed)) r112 { signed char b0:5; long long :0; struct { short b0:16; char :0; char z; } m2; char z; };
struct r113 { unsigned short :10; __attribute__((packed)) long b1:22; long m2; long b3:64; char z; };
union r114 { double m0; struct __attribute__((packed)) { char :8; unsigned long :63; char :8; __attribute__((aligned(16))) signed char :0; __attribute__((aligned(4))) unsigned short b4:16; long long :63; char z; } m1; char z; };
struct __attribute__((packed)) r115 { unsigned long :0; long :16; int :16; double m3; char z; };
struct r116 { long long b0:13; char z; };
struct __attribute__((packed)) r117 { unsigned long b0:5; char z; };
#pragma pack(2)
struct r118 { char m0[3]; unsigned char :7; char z; };
#pragma pack()
struct r119 { char :4; int m1; unsigned long :32; double m3; unsigned char :8; long m5; char z; };
struct __attribute__((packed)) r120 { _Bool :1; long m1; union { unsigned :0; struct { int m0; char m1; long b2:32; long m3; signed char b4:8; double m5; char z; } m1; struct { int m0; __attribute__((aligned(2))) unsigned long :1; char z; } m2; short m3; char z; } m2; char z; };
#pragma pack(4)
struct r121 { char m0; unsigned short :16; char z; };
#pragma pack()
struct r122 { unsigned long b0:32; char m1; char m2[3]; char z; };
struct r123 { __attribute__((aligned(8))) short b0:15; unsigned :25; long long b2:64; short m3; double m4; char z; };
struct r124 { struct { int m0; int m1; int m2; short :16; int b4:31; char z; } m0; char :0; struct { struct { int m0; long m1; double m2; double m3; _Bool b4:1; char z; } m0; long :14; unsigned short b2:15; double m3; long long :0; char z; } m2; signed char :6; int m4; char z; };
struct r125 { short :0; unsigned char b1:4; unsigned short :0; double m3; char z; };
struct r126 { long m0; long long :32; double m2; int b3:12; long long b4:24; unsigned long b5:64; char z; };
struct r127 { char b0:1; unsigned long b1:1; char z; };
struct r128 { struct { short :8; char m1; char m2; char z; } m0; __attribute__((aligned(4))) _Bool :1; long long b2:55; unsigned long b3:24; char z; };
#pragma pack(4)
struct r129 { __attribute__((aligned(16))) int b0:16; unsigned :32; struct { __attribute__((aligned(2))) unsigned :0; __attribute__((aligned(4))) unsigned char b1:7; char z; } m2; char z; };
#pragma pack()
union r130 { char m0; __attribute__((aligned(2))) unsigned long :0; unsigned char b2:3; unsigned :0; char m4[3]; unsigned char :0; char z; };
struct __attribute__((packed)) r131 { double m0; int b1:14; int b2:16; unsigned char :0; long long b4:47; char z; };
struct r132 { double m0; short m1; char z; };
struct r133 { char b0:8; char m1; unsigned :0; char z; };
#pragma pack(2)
struct r134 { __attribute__((aligned(16))) unsigned :16; char z; };
#pragma pack()
struct r135 { __attribute__((aligned(2))) long long b0:40; unsigned b1:1; double m2; unsigned :0; _Bool :0; char z; };
struct r136 { long :0; char b1:5; int b2:2; unsigned short :16; long m4; char z; };
struct r137 { long long b0:32; double m1; long long b2:1; char z; };
struct r138 { char :7; _Bool :0; struct { short :7; char z; } m2; char z; };
#pragma pack(1)
struct r139 { unsigned short :15; unsigned char :6; char z; };
#pragma pack()
union r140 { char m0; char z; };
struct r141 { char b0:4; int :1; char z; };
struct r142 { __attribute__((aligned(8))) unsigned :0; double m1; double m2; unsigned long b3:28; unsigned char :1; _Bool :1; char z; };
struct r143 { unsigned short b0:15; double m1; char z; };
struct r144 { struct { long m0; char z; } m0; struct { char b0:1; char z; } m1; char m2[3]; __attribute__((aligned(1))) unsigned char b3:4; unsigned char :8; char z; };
union r145 { int b0:27; signed char :1; int m2; char z; };
struct r146 { unsigned char :0; __attribute__((packed)) long long b1:63; int m2; unsigned char b3:4; char z; };
struct r147 { struct { struct { long long :13; char z; } m0; char m1; unsigned short :1; long b3:32; char z; } m0; struct { long m0; long long b1:50; long m2; int m3; unsigned short b4:3; double m5; char z; } m1; long long :1; char z; };
union r148 { unsigned :19; long long b1:44; _Bool :1; long m3; int m4; char z; };
struct r149 { _Bool :1; int b1:27; int b2:14; signed char b3:4; double m4; char z; };
union r150 { int :0; int m1; char :7; int m3; __attribute__((packed)) unsigned short :0; char z; };
struct r151 { char m0; __attribute__((packed)) short b1:16; char b2:8; char :1; char z; };
struct r152 { unsigned char b0:1; short :1; char z; };
struct r153 { int m0; char m1[3]; char z; };
struct r154 { unsigned char :5; signed char b1:4; char z; };
struct r155 { unsigned char b0:1; _Bool :0; char z; };
struct r156 { long long b0:64; int b1:1; unsigned b2:3; long long :32; char z; };
struct r157 { __attribute__((aligned(1))) long long :9; unsigned char :0; struct { unsigned char b0:1; char :0; char z; } m2; _Bool :1; double m4; char z; };
struct r158 { __attribute__((packed)) char :0; char m1; char z; };
struct r159 { __attribute__((packed)) _Bool :0; unsigned char :2; short m2; long long b3:34; short :1; char z; };
struct __attribute__((packed)) r160 { long long :3; int m1; char z; };
struct r161 { long :25; double m1; _Bool b2:1; char :1; char z; };
struct r162 { char b0:8; __attribute__((packed)) int :20; double m2; int :1; long long :31; char :0; char z; };
struct r163 { unsigned long :0; char z; };
struct r164 { char m0[3]; char z; };
struct r165 { __attribute__((packed)) unsigned short :11; __attribute__((packed)) short b1:15; unsigned b2:31; char z; };
struct r166 { int b0:1; char z; };
struct r167 { char b0:7; unsigned :2; signed char :6; __attribute__((aligned(16))) short b3:15; char z; };
union r168 { unsigned char b0:7; long long b1:58; signed char :0; unsigned long :64; char z; };
struct r169 { double m0; char z; };
struct r170 { short :8; unsigned char b1:7; unsigned b2:18; long long :19; unsigned long b4:1; char m5[3]; char z; };
#pragma pack(4)
struct __attribute__((packed)) r171 { int :0; short m1; long m2; char z; };
#pragma pack()
struct r172 { long :19; long m1; char z; };
struct r173 { _Bool b0:1; char z; };
struct r174 { __attribute__((aligned(4))) short b0:1; __attribute__((aligned(4))) signed char b1:4; __attribute__((packed)) short b2:1; char z; };
struct __attribute__((packed)) r175 { unsigned char :0; short m1; long long :7; __attribute__((aligned(2))) unsigned b3:16; char z; };
#pragma pack(1)
struct r176 { __attribute__((aligned(4))) unsigned short :0; unsigned b1:16; long long b2:63; int b3:32; signed char :1; __attribute__((aligned(8))) unsigned short b5:8; char z; };
#pragma pack()
struct r177 { unsigned :24; double m1; short m2; char b3:1; int b4:16; char z; };
struct r178 { unsigned short b0:15; short m1; _Bool :0; unsigned :0; short :0; char m5[3]; char z; };
struct r179 { unsigned char b0:7; signed char :6; char z; };
struct __attribute__((packed)) r180 { __attribute__((aligned(1))) unsigned short :3; char z; };
union r181 { unsigned char b0:7; double m1; __attribute__((packed)) long b2:36; short m3; struct { unsigned long :38; signed char :5; unsigned char :0; unsigned short :0; char m4; double m5; char z; } m4; long m5; char z; };
struct r182 { unsigned long :0; char z; };
struct r183 { long :1; char z; };
struct r184 { _Bool :0; double m1; signed char :0; short m3; char z; };
#pragma pack(1)
struct __attribute__((packed)) r185 { unsigned long b0:63; signed char b1:2; struct __attribute__((packed)) { char m0; long :0; char z; } m2; char z; };
#pragma pack()
struct r186 { struct { unsigned b0:12; short b1:15; signed char b2:5; int m3; long long :64; unsigned short :4; char z; } m0; char b1:2; short :0; int m3; char m4; _Bool :0; char z; };
union r187 { long :0; long :0; short :0; char z; };
struct r188 { int :31; __attribute__((aligned(4))) char :7; long long :43; _Bool :0; char z; };
struct __attribute__((packed)) r189 { unsigned long :0; long :63; char z; };
struct r190 { long m0; double m1; signed char b2:4; short :0; char z; };
struct r191 { unsigned :0; double m1; int m2; unsigned long b3:32; char z; };
struct r192 { long b0:52; int m1; _Bool b2:1; long long :1; signed char :8; __attribute__((aligned(4))) unsigned long b5:10; char z; };
struct __attribute__((packed)) r193 { long m0; char m1; char z; };
union r194 { char m0[3]; double m1; char m2; long b3:63; char z; };
struct r195 { int m0; long b1:9; __attribute__((packed)) unsigned :1; signed char :0; char z; };
union r196 { char m0[3]; short :0; char z; };
struct r197 { unsigned b0:28; unsigned :1; unsigned long :0; int :0; unsigned short :0; char z; };
union r198 { long long b0:1; unsigned char :0; _Bool :0; unsigned long :63; _Bool b4:1; char z; };
struct r199 { unsigned char :8; __attribute__((packed)) short :0; long long :1; short b3:7; _Bool b4:1; char z; };
struct r200 { long b0:32; _Bool b1:1; unsigned short :3; unsigned short :0; char z; };
struct r201 { double m0; _Bool b1:1; char z; };
struct __attribute__((packed)) r202 { int m0; long long b1:37; char z; };
struct r203 { unsigned short :0; unsigned char :0; char z; };
struct __attribute__((packed)) r204 { unsigned short :8; unsigned :7; long b2:31; char z; };
struct r205 { __attribute__((packed)) unsigned b0:32; short m1; long b2:53; struct { long :36; char z; } m3; double m4; char z; };
struct r206 { char m0; long m1; struct { signed char :0; char z; } m2; long m3; unsigned short b4:15; char z; };
struct r207 { short b0:14; char z; };
#pragma pack(4)
struct r208 { short b0:8; char b1:4; __attribute__((packed)) char b2:5; __attribute__((packed)) unsigned long :5; char z; };
#pragma pack()
struct r209 { signed char b0:1; unsigned b1:19; char z; };
struct r210 { short m0; char m1[3]; long :0; char z; };
#pragma pack(2)
struct r211 { short :1; unsigned short :0; int :0; unsigned long b3:62; __attribute__((packed)) unsigned b4:31; struct { unsigned :1; short m1; long long b2:1; short :0; unsigned char b4:8; char z; } m5; char z; };
#pragma pack()
struct __attribute__((packed)) r212 { double m0; double m1; long long :40; long long b3:23; int m4; char z; };
struct r213 { char :4; char z; };
struct r214 { unsigned b0:29; char z; };
struct __attribute__((packed)) r215 { long m0; int :0; unsigned char :0; char :5; __attribute__((aligned(4))) long long b4:18; char z; };
#pragma pack(1)
union r216 { unsigned b0:1; short m1; char z; };
#pragma pack()
struct __attribute__((packed)) r217 { __attribute__((aligned(1))) short :0; long :54; char z; };
struct r218 { struct { short m0; char z; } m0; long long b1:51; unsigned :9; unsigned short b3:15; __attribute__((aligned(4))) unsigned char b4:4; char z; };
struct r219 { __attribute__((aligned(1))) unsigned char b0:8; __attribute__((packed)) unsigned char :0; char m2[3]; char z; };
struct r220 { long b0:32; union __attribute__((packed)) { char :0; char m1; char z; } m1; struct { unsigned long :0; signed char :1; unsigned b2:31; short :0; char z; } m2; long m3; unsigned :32; char z; };
struct r221 { long m0; signed char :0; unsigned short :1; struct __attribute__((packed)) { char b0:4; __attribute__((packed)) unsigned char :4; long m2; char m3[3]; unsigned short :5; char z; } m3; char z; };
struct r222 { struct { double m0; char m1[3]; signed char b2:4; char z; } m0; unsigned :0; struct { unsigned :0; short b1:10; char z; } m2; long :0; char z; };
struct r223 { __attribute__((packed)) int b0:17; char z; };
#pragma pack(4)
struct r224 { long long :0; __attribute__((packed)) char b1:3; double m2; __attribute__((packed)) unsigned b3:32; unsigned b4:8; short b5:2; char z; };
#pragma pack()
struct r225 { char m0[3]; short :0; unsigned long b2:64; char m3; char m4; char z; };
struct r226 { signed char :4; char z; };
struct r227 { unsigned char :0; char b1:7; char z; };
struct r228 { long m0; signed char b1:8; long b2:63; char m3[3]; struct { short m0; unsigned char b1:1; char z; } m4; __attribute__((aligned(16))) int b5:32; char z; };
struct r229 { struct { unsigned short :13; int m1; char m2; __attribute__((packed)) long long :64; __attribute__((packed)) long b4:64; char z; } m0; char m1; char m2; char z; };
struct r230 { int m0; unsigned char :0; long m2; short m3; signed char b4:7; char z; };
struct r231 { unsigned char :5; unsigned short b1:8; signed char :7; __attribute__((aligned(16))) long b3:63; char m4; char z; };
union r232 { _Bool :1; long :1; short :0; unsigned char b3:7; char z; };
struct r233 { char m0; char z; };
struct r234 { long :32; __attribute__((aligned(8))) unsigned char b1:4; int m2; char m3[3]; char z; };
struct r235 { __attribute__((aligned(4))) int b0:32; char z; };
struct r236 { int m0; short :13; int m2; long long :63; int :16; char z; };
struct __attribute__((packed)) r237 { int :12; unsigned long b1:63; unsigned long :10; int m3; char z; };
struct r238 { double m0; int :0; struct { char m0[3]; char b1:3; int b2:31; __attribute__((packed)) long b3:63; char z; } m2; int m3; unsigned char b4:3; char z; };
struct r239 { short :16; long b1:13; long long :30; int m3; char z; };
#pragma pack(2)
struct r240 { __attribute__((aligned(4))) long long :31; double m1; short m2; long long :64; __attribute__((aligned(2))) long long b4:64; __attribute__((packed)) long long :1; char z; };
#pragma pack()
struct __attribute__((packed)) r241 { struct { int b0:32; unsigned b1:31; char m2[3]; int b3:31; __attribute__((packed)) int b4:32; long m5; char z; } m0; union { char m0; int m1; long long :1; char z; } m1; __attribute__((packed)) long b2:64; short m3; char z; };
union r242 { double m0; long long :63; short b2:16; unsigned short :0; int m4; char z; };
union r243 { char m0[3]; char z; };
struct r244 { long m0; signed char :7; long long b2:64; __attribute__((packed)) _Bool b3:1; long m4; long long b5:1; char z; };
struct r245 { _Bool :1; long m1; char z; };
struct r246 { unsigned char :0; char m1[3]; char m2; char m3[3]; char m4[3]; int b5:9; char z; };
struct r247 { __attribute__((aligned(16))) signed char :1; char m1; signed char b2:7; unsigned short b3:7; signed char b4:4; char z; };
struct r248 { int :0; char z; };
struct r249 { signed char :0; short :1; char b2:4; unsigned short :12; double m4; short m5; char z; };
struct r250 { double m0; struct __attribute__((packed)) { unsigned long :0; __attribute__((aligned(16))) signed char :1; int :31; char m3; int :1; long b5:32; char z; } m1; char z; };
struct r251 { unsigned short b0:15; int m1; short b2:15; struct { char m0; char m1[3]; char m2; int m3; char z; } m3; char z; };
struct r252 { long long :0; __attribute__((aligned(1))) long :0; long m2; char z; };
union __attribute__((packed)) r253 { int m0; char m1[3]; _Bool :0; unsigned char :8; unsigned short b4:16; __attribute__((packed)) unsigned char :8; char z; };
#pragma pack(1)
struct r254 { short :15; char z; };
#pragma pack()
union r255 { unsigned char b0:3; char z; };
struct __attribute__((packed)) r256 { __attribute__((aligned(16))) unsigned long :0; char z; };
struct r257 { long long :32; unsigned short b1:13; long long :0; unsigned long :7; unsigned long b4:48; char z; };
struct r258 { unsigned long :0; struct { __attribute__((aligned(2))) unsigned :12; unsigned char :0; long m2; __attribute__((packed)) int b3:15; char z; } m1; long m2; char z; };
struct r259 { char m0; unsigned short :15; int m2; struct { unsigned short :14; double m1; char z; } m3; __attribute__((packed)) char b4:3; _Bool :0; char z; };
struct r260 { long m0; char m1[3]; char m2; char z; };
struct r261 { long m0; long long b1:43; unsigned char :4; int :11; char b4:7; char z; };
struct r262 { int :16; unsigned long :64; __attribute__((aligned(4))) unsigned char b2:4; char z; };
union r263 { long m0; __attribute__((packed)) _Bool :0; unsigned b2:31; _Bool b3:1; char z; };
struct r264 { unsigned short :10; char m1; unsigned b2:6; char z; };
union r265 { __attribute__((aligned(4))) unsigned b0:31; char z; };
struct r266 { char m0[3]; __attribute__((aligned(8))) short :0; unsigned long b2:32; double m3; char z; };
struct __attribute__((packed)) r267 { short m0; char m1[3]; double m2; long long b3:55; _Bool :0; char z; };
struct __attribute__((packed)) r268 { double m0; int m1; char z; };
struct r269 { unsigned short :0; short :15; char z; };
struct r270 { long long :21; char m1[3]; struct { char m0; char z; } m2; struct { union { unsigned :0; __attribute__((aligned(1))) unsigned short b1:5; unsigned short b2:1; long :63; long :0; char z; } m0; char m1; long m2; char z; } m3; short :16; char z; };
struct r271 { char :8; short m1; long :0; unsigned long b3:41; unsigned long :0; short m5; char z; };
#pragma pack(2)
union r272 { int :0; char m1; unsigned short :15; long long :32; char z; };
#pragma pack()
#pragma pack(1)
union r273 { long m0; char m1; int m2; char z; };
#pragma pack()
struct r274 { unsigned short b0:16; double m1; __attribute__((packed)) long long b2:63; unsigned short :0; long long b4:41; char z; };
#pragma pack(1)
struct r275 { unsigned char b0:1; char m1; int :0; char b3:1; long long b4:64; __attribute__((packed)) int b5:16; char z; };
#pragma pack()
struct r276 { char b0:7; char z; };
union r277 { unsigned b0:10; short b1:15; char z; };
struct __attribute__((packed)) r278 { signed char b0:8; unsigned short :0; signed char b2:4; char z; };
#pragma pack(2)
struct r279 { long m0; char z; };
#pragma pack()
union r280 { __attribute__((packed)) unsigned short :0; __attribute__((packed)) long :1; int b2:16; long :13; short b4:16; __attribute__((packed)) unsigned char b5:8; char z; };
struct r281 { int m0; struct { unsigned long b0:13; unsigned char :8; long long :64; long m3; unsigned char :8; char z; } m1; int m2; _Bool :0; int b4:10; char m5[3]; char z; };
struct r282 { _Bool :0; short m1; __attribute__((packed)) char :1; unsigned long b3:32; long m4; char z; };
struct r283 { int :15; short :0; int m2; double m3; signed char :0; int m5; char z; };
struct r284 { signed char :7; __attribute__((aligned(1))) long :0; double m2; int :11; unsigned long :0; char z; };
struct r285 { unsigned short b0:8; long m1; int m2; char z; };
struct r286 { unsigned short :15; char z; };
struct r287 { char m0[3]; signed char b1:4; int m2; char :7; __attribute__((aligned(16))) long :32; short m5; char z; };
struct r288 { struct { unsigned long :32; __attribute__((aligned(8))) _Bool b1:1; __attribute__((aligned(8))) unsigned short :16; short m3; struct { long m0; long :0; char z; } m4; char m5; char z; } m0; char :0; __attribute__((aligned(4))) int :0; long long b3:27; char z; };
#pragma pack(1)
struct r289 { short :15; char z; };
#pragma pack()
struct r290 { char :0; _Bool :1; __attribute__((packed)) unsigned short b2:1; _Bool :0; int m4; char z; };
union r291 { double m0; __attribute__((packed)) unsigned :16; char z; };
union r292 { __attribute__((aligned(16))) unsigned char :0; int :31; unsigned :0; short m3; char z; };
struct __attribute__((packed)) r293 { unsigned long :1; long m1; char m2; unsigned b3:23; char z; };
struct r294 { long :1; char m1; unsigned char b2:4; unsigned :16; short m4; char z; };
struct r295 { long b0:1; __attribute__((packed)) long :31; long m2; char z; };
struct r296 { double m0; long long b1:63; unsigned short :0; char m3[3]; char z; };
struct r297 { unsigned short :0; struct { long b0:1; long m1; struct { char m0; char :7; __attribute__((aligned(4))) _Bool :0; signed char :4; char z; } m2; char :0; _Bool :1; double m5; char z; } m1; char z; };
struct r298 { unsigned char :4; long b1:42; signed char b2:1; long m3; __attribute__((aligned(8))) long long b4:63; char z; };
struct r299 { unsigned long :53; double m1; unsigned char b2:2; char m3[3]; char m4; struct { unsigned short b0:5; __attribute__((packed)) unsigned b1:15; char z; } m5; char z; };
