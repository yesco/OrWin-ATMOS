// ivm-btable.c - for run_ivm in ivm.c
// 
// Dispatch by binary search, plain gotos.
//
// #included in run_ivm() with -DUSE_BTABLE.
// 
// Works on any compiler (no labels as values, no switch):
//   89 op ranges, 6-7 compares for any op.
//
// GENERATED from ivm-jtable.c:
// 
//   python3 ivm-tree.py ivm-jtable.c > ivm-btable.c
// 

  if (op & 0x80) goto op_hibit;

  if (op < 'R') {
    if (op < '<') {
      if (op < '+') {
        if (op < '%') {
          if (op < '"') {
            if (op < '!') goto op_sp;
            goto op_bang;
          }
          if (op < '#') goto op_str;
          if (op < '$') goto op_fix;
          goto op_dollar;
        }
        if (op < '(') {
          if (op < '&') goto op_mod;
          if (op < '\'') goto op_and;
          goto op_ri;
        }
        if (op < ')') goto op_idxl;
        if (op < '*') goto op_idxs;
        goto op_mul;
      }
      if (op < '0') {
        if (op < '-') {
          if (op < ',') goto op_add;
          goto op_wi;
        }
        if (op < '.') goto op_sub;
        if (op < '/') goto op_dot;
        goto op_div;
      }
      if (op < '9') {
        if (op < '1') goto op_0;
        if (op < '8') goto op_17;
        goto op_8;
      }
      if (op < ':') goto op_9;
      if (op < ';') goto op_colon;
      goto op_semi;
    }
    if (op < 'G') {
      if (op < 'A') {
        if (op < '>') {
          if (op < '=') goto op_lt;
          goto op_eq;
        }
        if (op < '?') goto op_gt;
        if (op < '@') goto op_not;
        goto op_at;
      }
      if (op < 'D') {
        if (op < 'B') goto op_A;
        if (op < 'C') goto op_B;
        goto op_C;
      }
      if (op < 'E') goto op_D;
      if (op < 'F') goto op_E;
      goto op_F;
    }
    if (op < 'L') {
      if (op < 'I') {
        if (op < 'H') goto op_G;
        goto op_H;
      }
      if (op < 'J') goto op_I;
      if (op < 'K') goto op_J;
      goto op_K;
    }
    if (op < 'O') {
      if (op < 'M') goto op_L;
      if (op < 'N') goto op_M;
      goto op_N;
    }
    if (op < 'P') goto op_O;
    if (op < 'Q') goto op_P;
    goto op_Q;
  }
  if (op < 'h') {
    if (op < ']') {
      if (op < 'W') {
        if (op < 'T') {
          if (op < 'S') goto op_R;
          goto op_S;
        }
        if (op < 'U') goto op_T;
        if (op < 'V') goto op_U;
        goto op_V;
      }
      if (op < 'Z') {
        if (op < 'X') goto op_W;
        if (op < 'Y') goto op_X;
        goto op_Y;
      }
      if (op < '[') goto op_Z;
      if (op < 0x5C) goto op_bidxl;
      goto op_unk;
    }
    if (op < 'b') {
      if (op < '_') {
        if (op < '^') goto op_bidxs;
        goto op_xor;
      }
      if (op < '`') goto op__;
      if (op < 'a') goto op_addr;
      goto op_sidxl;
    }
    if (op < 'e') {
      if (op < 'c') goto op_sidxs;
      if (op < 'd') goto op_c;
      goto op_d;
    }
    if (op < 'f') goto op_e;
    if (op < 'g') goto op_f;
    goto op_g;
  }
  if (op < 't') {
    if (op < 'm') {
      if (op < 'j') {
        if (op < 'i') goto op_unk;
        goto op_bi;
      }
      if (op < 'k') goto op_bj;
      if (op < 'l') goto op_k;
      goto op_l;
    }
    if (op < 'q') {
      if (op < 'n') goto op_m;
      if (op < 'o') goto op_n;
      goto op_unk;
    }
    if (op < 'r') goto op_q;
    if (op < 's') goto op_r;
    goto op_s;
  }
  if (op < 'z') {
    if (op < 'w') {
      if (op < 'u') goto op_t;
      if (op < 'v') goto op_u;
      goto op_v;
    }
    if (op < 'x') goto op_w;
    if (op < 'y') goto op_x;
    goto op_y;
  }
  if (op < '}') {
    if (op < '{') goto op_z;
    if (op < '|') goto op_shl;
    goto op_or;
  }
  if (op < '~') goto op_shr;
  if (op < 0x7F) goto op_bnot;
  goto op_DEL;
