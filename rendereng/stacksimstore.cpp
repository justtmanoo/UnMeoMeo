#include "stacksim.hpp"

namespace unmeo {

static std::vector<std::string> splitStoreNames(const std::string& ar) {
    std::vector<std::string> out;
    size_t p = 0;
    while (p <= ar.size()) {
        size_t c = ar.find(',', p);
        std::string piece = (c == std::string::npos) ? ar.substr(p) : ar.substr(p, c - p);
        size_t a = piece.find_first_not_of(' ');
        size_t b = piece.find_last_not_of(' ');
        if (a != std::string::npos) out.push_back(piece.substr(a, b - a + 1));
        if (c == std::string::npos) break;
        p = c + 1;
    }
    return out;
}

static bool junkTgt(const std::string& nm) {
    return isCjkText(nm) || nm == "_";
}

int StackSim::handleStore(int i, int end) {
    const std::vector<Ins>& in = *ins;
    const Ins& o = in[(size_t)i];
    const std::string& op = o.op;
    const std::string& ar = o.argrepr;
    if (op == "STORE_FAST_LOAD_FAST" || op == "STORE_FAST_STORE_FAST") {
        std::vector<std::string> names = splitStoreNames(ar);
        if (pendingActive) {
            if (op == "STORE_FAST_STORE_FAST") {
                for (auto& nn : names) if (!junkTgt(nn)) pendingTargets.push_back(nn);
            } else {
                pendingTargets.push_back(names[0]);
            }
            if ((int)pendingTargets.size() >= pendingCount) {
                emit(joinNames(pendingTargets) + " = " + pendingExpr);
                pendingActive = false;
            }
            return i + 1;
        }
        if (op == "STORE_FAST_LOAD_FAST") {
            std::string v = rvText(pop(), *al);
            std::string nm = names[0];
            if (!junkTgt(nm)) emit(nm + " = " + v);
            push(RVal::plain(rn(names[1])));
        } else {
            std::string va = rvText(pop(), *al);
            std::string vb = rvText(pop(), *al);
            std::string a = names[0], b = names[1];
            if (!junkTgt(a) && !junkTgt(b)) emit(a + ", " + b + " = " + va + ", " + vb);
        }
        return i + 1;
    }
    if (op == "STORE_NAME" || op == "STORE_GLOBAL" || op == "STORE_FAST") {
        RVal v = pop();
        std::string nm = rn(renName(o.nameval, *al));
        if (pendingActive) {
            if (!junkTgt(nm)) pendingTargets.push_back(nm);
            if ((int)pendingTargets.size() >= pendingCount) {
                emit(joinNames(pendingTargets) + " = " + pendingExpr);
                pendingActive = false;
            }
            return i + 1;
        }
        if (v.isKind("AUG")) {
            std::string a = v.text, aop = v.extra[0], b = v.extra[1];
            if (!junkTgt(nm)) {
                if (nm == a) emit(nm + " " + aop + "= " + b);
                else emit(nm + " = (" + a + " " + aop + " " + b + ")");
            }
            return i + 1;
        }
        if (v.isKind("IMPORT")) {
            std::string mod = v.text;
            std::string frm = v.extra.empty() ? "" : v.extra[0];
            std::string root = mod.substr(0, mod.find('.'));
            if (frm.empty()) {
                if (nm == root) emit("import " + mod);
                else emit("import " + mod + " as " + nm);
            }
            return i + 1;
        }
        if (v.isKind("IMPORTFROM")) {
            std::string mod = v.extra.empty() ? "??" : v.extra[0];
            std::string inm = v.text;
            if (nm == inm) emit("from " + mod + " import " + inm);
            else emit("from " + mod + " import " + inm + " as " + nm);
            return i + 1;
        }
        if (junkTgt(nm)) return i + 1;
        emit(nm + " = " + rvText(v, *al));
        return i + 1;
    }
    if (op == "STORE_DEREF") {
        RVal v0 = pop();
        std::string nm = rn(o.nameval);
        if (v0.isKind("IMPORT")) {
            std::string mod = v0.text;
            std::string frm = v0.extra.empty() ? "" : v0.extra[0];
            std::string root = mod.substr(0, mod.find('.'));
            if (frm.empty()) {
                if (nm == root) emit("import " + mod);
                else emit("import " + mod + " as " + nm);
            }
            return i + 1;
        }
        if (!junkTgt(nm)) emit(nm + " = " + rvText(v0, *al));
        return i + 1;
    }
    if (op == "STORE_ATTR") {
        std::string obj = rvText(pop(), *al);
        std::string val = rvText(pop(), *al);
        emit(obj + "." + o.nameval + " = " + val);
        return i + 1;
    }
    if (op == "STORE_SUBSCR") {
        std::string key = rvText(pop(), *al);
        std::string cnt = rvText(pop(), *al);
        std::string val = rvText(pop(), *al);
        emit(cnt + "[" + key + "] = " + val);
        return i + 1;
    }
    if (op == "STORE_SLICE") {
        std::string obj = rvText(pop(), *al);
        std::string c = rvText(pop(), *al);
        std::string b = rvText(pop(), *al);
        std::string a = rvText(pop(), *al);
        if (b == "None") b = "";
        if (c == "None") c = "";
        emit(obj + "[" + b + ":" + c + "] = " + a);
        return i + 1;
    }
    return i + 1;
}

}
