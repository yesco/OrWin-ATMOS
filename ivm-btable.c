// ivm-btable.c - for run_ivm in ivm.c
// 
// Dispatch by binary search, plain gotos.
//
// #included in run_ivm() with -DUSE_BTABLE.
// 
// Works on any compiler (no labels as values, no switch):
//   87 op ranges, 6-7 compares for any op.
//
// GENERATED from ivm-jtable.c:
// 
//   python3 ivm-tree.py ivm-jtable.c > ivm-btable.c
// 

  if (op & 0x80) goto op_hibit;

  if (op < 'Q') {
    if (op < ';') {
      if (op < '*') {
        if (op < '%') {
          if (op < '"') {
            if (op < '!') goto op_sp;
            goto op_bang;
          }
          if (op < '#') goto op_str;
          if (op < '$') goto op_time;
          goto op_dollar;
        }
        if (op < '\'') {
          if (op < '&') goto op_mod;
          goto op_and;
        }
        if (op < '(') goto op_ri;
        if (op < ')') goto op_idxl;
        goto op_idxs;
      }
      if (op < '/') {
        if (op < ',') {
          if (op < '+') goto op_mul;
          goto op_add;
        }
        if (op < '-') goto op_wi;
        if (op < '.') goto op_sub;
        goto op_dot;
      }
      if (op < '8') {
        if (op < '0') goto op_div;
        if (op < '1') goto op_0;
        goto op_17;
      }
      if (op < '9') goto op_8;
      if (op < ':') goto op_9;
      goto op_colon;
    }
    if (op < 'F') {
      if (op < '@') {
        if (op < '=') {
          if (op < '<') goto op_semi;
          goto op_lt;
        }
        if (op < '>') goto op_eq;
        if (op < '?') goto op_gt;
        goto op_not;
      }
      if (op < 'C') {
        if (op < 'A') goto op_at;
        if (op < 'B') goto op_A;
        goto op_B;
      }
      if (op < 'D') goto op_C;
      if (op < 'E') goto op_D;
      goto op_E;
    }
    if (op < 'K') {
      if (op < 'H') {
        if (op < 'G') goto op_F;
        goto op_G;
      }
      if (op < 'I') goto op_H;
      if (op < 'J') goto op_I;
      goto op_J;
    }
    if (op < 'N') {
      if (op < 'L') goto op_K;
      if (op < 'M') goto op_L;
      goto op_M;
    }
    if (op < 'O') goto op_N;
    if (op < 'P') goto op_O;
    goto op_P;
  }
  if (op < 'i') {
    if (op < 0x5C) {
      if (op < 'V') {
        if (op < 'S') {
          if (op < 'R') goto op_Q;
          goto op_R;
        }
        if (op < 'T') goto op_S;
        if (op < 'U') goto op_T;
        goto op_U;
      }
      if (op < 'Y') {
        if (op < 'W') goto op_V;
        if (op < 'X') goto op_W;
        goto op_X;
      }
      if (op < 'Z') goto op_Y;
      if (op < '[') goto op_Z;
      goto op_bidxl;
    }
    if (op < 'a') {
      if (op < '^') {
        if (op < ']') goto op_unk;
        goto op_bidxs;
      }
      if (op < '_') goto op_xor;
      if (op < '`') goto op_unk;
      goto op_addr;
    }
    if (op < 'e') {
      if (op < 'b') goto op_sidxl;
      if (op < 'c') goto op_sidxs;
      goto op_unk;
    }
    if (op < 'f') goto op_e;
    if (op < 'g') goto op_f;
    goto op_unk;
  }
  if (op < 'u') {
    if (op < 'n') {
      if (op < 'k') {
        if (op < 'j') goto op_bi;
        goto op_bj;
      }
      if (op < 'l') goto op_k;
      if (op < 'm') goto op_l;
      goto op_m;
    }
    if (op < 'r') {
      if (op < 'o') goto op_n;
      if (op < 'q') goto op_unk;
      goto op_q;
    }
    if (op < 's') goto op_r;
    if (op < 't') goto op_s;
    goto op_t;
  }
  if (op < 'z') {
    if (op < 'w') {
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
