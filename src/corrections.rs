//! Personal substitutions run on the local ASR final, never on drafts or audio.
use crate::polish;
use serde_json::Value;
use std::{collections::BTreeMap, fs, path::Path};

#[derive(Default)]
pub struct Corrections {
    pub text: String,
    pub hints: BTreeMap<String, String>,
}

pub fn load(dir: &Path, raw: &str) -> Option<Corrections> {
    let path = dir.join("corrections.json");
    if !fs::symlink_metadata(&path).ok()?.is_file() {
        return None;
    }
    let book: Value = serde_json::from_slice(&fs::read(path).ok()?).ok()?;
    if book["enabled"] != true {
        return None;
    }
    let mut rules = Vec::new();
    for (wrong, right) in book["words"].as_object()? {
        let right = right.as_str()?;
        if ![wrong.as_str(), right].into_iter().all(valid_term) {
            return None;
        }
        rules.push((wrong.as_str(), right));
    }
    rules.sort_by_key(|(wrong, _)| std::cmp::Reverse(wrong.len()));
    apply(raw, &rules)
}

fn valid_term(word: &str) -> bool {
    word.trim() == word
        && word.chars().any(char::is_alphabetic)
        && word.chars().count() <= 64
        && word
            .chars()
            .all(|c| c.is_alphanumeric() || " _-.+#".contains(c))
}

fn literal(clause: &str) -> bool {
    [
        "识别成",
        "识别为",
        "写成",
        "听成",
        "误识别",
        "错写",
        "转写成",
        "是错的",
        "写错",
        "错字",
        "错词",
        "拼写",
        "命令",
        "路径",
    ]
    .iter()
    .any(|hint| clause.contains(hint))
        || clause.contains(" --")
        || [
            "$ ", "git ", "sudo ", "cd ", "rm ", "echo ", "python ", "cargo ", "npm ", "pip ",
        ]
        .iter()
        .any(|prefix| clause.trim_start().starts_with(prefix))
}

fn matches(left: &str, rest: &str, wrong: &str) -> bool {
    let Some(prefix) = rest.get(..wrong.len()) else {
        return false;
    };
    if !prefix.eq_ignore_ascii_case(wrong) {
        return false;
    }
    let tail = &rest[wrong.len()..];
    let joined = |c: char| c.is_ascii_alphanumeric() || "_-/\\@#=".contains(c);
    // Keep explicit spelling examples such as 画画的画 intact.
    !left.ends_with(joined)
        && !left.ends_with('.')
        && !tail.starts_with(joined)
        && !tail.starts_with(':')
        && !tail
            .strip_prefix('.')
            .is_some_and(|s| s.starts_with(char::is_alphanumeric))
        && !left.strip_suffix('的').is_some_and(|s| s.ends_with(wrong))
        && !tail
            .trim_start_matches(wrong)
            .strip_prefix('的')
            .is_some_and(|s| s.starts_with(wrong))
}

fn quote_end(c: char) -> Option<char> {
    match c {
        '“' => Some('”'),
        '‘' => Some('’'),
        '「' => Some('」'),
        '『' => Some('』'),
        '"' | '\'' | '`' => Some(c),
        _ => None,
    }
}

fn apply(raw: &str, rules: &[(&str, &str)]) -> Option<Corrections> {
    if rules.is_empty() {
        return None;
    }
    let mut result = Corrections::default();
    result.text.reserve(raw.len());
    let mut quote = None;
    for clause in raw.split_inclusive(['，', '。', '！', '？', '；', ',', ';', '\n']) {
        let skip = literal(clause);
        let mut rest = clause;
        while let Some(c) = rest.chars().next() {
            let left = &clause[..clause.len() - rest.len()];
            let letter = |c: char| c.is_ascii_alphabetic();
            let apostrophe = matches!(c, '\'' | '’')
                && left.ends_with(letter)
                && rest[c.len_utf8()..].starts_with(letter);
            if quote.is_some() {
                if !apostrophe && quote == Some(c) {
                    quote = None;
                }
            } else if let Some(end) = quote_end(c).filter(|_| !apostrophe) {
                quote = Some(end);
            } else if !skip {
                if let Some(&(wrong, right)) =
                    rules.iter().find(|(wrong, _)| matches(left, rest, wrong))
                {
                    result.text.push_str(right);
                    if &rest[..wrong.len()] != right {
                        result.hints.insert(wrong.to_owned(), right.to_owned());
                    }
                    rest = &rest[wrong.len()..];
                    continue;
                }
            }
            result.text.push(c);
            rest = &rest[c.len_utf8()..];
        }
    }
    (result.text != raw
        && ['不', '没', '勿', '别', '无']
            .iter()
            .all(|&c| raw.matches(c).count() == result.text.matches(c).count())
        && polish::check_constraints(raw, &result.text).is_ok())
    .then_some(result)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn distinguish_apostrophes_examples_and_repeated_terms() {
        let rules = [("蓝图", "Blue"), ("lue", "Blue")];
        let fixed = apply("Don't change 'lue', try 蓝图 and Blue", &rules).unwrap();
        assert_eq!(fixed.text, "Don't change 'lue', try Blue and Blue");
        assert_eq!(
            fixed.hints,
            BTreeMap::from([("蓝图".into(), "Blue".into())])
        );
        assert!(apply("把 Blue 识别成 lue，lue 是错的。", &rules).is_none());
        assert!(apply("未授权", &[("未授权", "已授权")]).is_none());
        assert!(apply("第２版", &[("第２版", "第３版")]).is_none());
    }

    #[test]
    fn only_hint_at_matched_rules_once() {
        let rules = [
            ("蓝图云", "Blue"),
            ("蓝图", "plan"),
            ("lue", "blue"),
            ("私词", "private"),
        ];
        let fixed = apply("蓝图云和蓝图云，LUE 和 lue，‘私词’", &rules).unwrap();
        assert_eq!(fixed.hints.len(), 2);
        assert_eq!(fixed.hints["蓝图云"], "Blue");
        assert_eq!(fixed.hints["lue"], "blue");
    }

    #[test]
    fn correct_prose_once_without_rewriting_examples_or_identifiers() {
        let rules = [
            ("蓝图云", "Blue"),
            ("蓝图", "plan"),
            ("lue", "blue"),
            ("plan", "other"),
        ];
        let corrected = apply("打开蓝图云和蓝图，试试 LUE。", &rules).unwrap();
        assert_eq!(corrected.text, "打开Blue和plan，试试 blue。");
        assert_eq!(corrected.hints.len(), 3);
        assert_eq!(corrected.hints["lue"], "blue");
        assert!(!corrected.hints.contains_key("plan"));
        for text in [
            "glue value lue_2 /opt/蓝图/a lue.rs",
            "--lue",
            "git add lue",
            "刚才识别成了蓝图",
            "“蓝图，lue” 和 `蓝图`",
        ] {
            assert!(apply(text, &rules).is_none(), "{text}");
        }
        assert_eq!(
            apply("说的画，画画的画", &[("画", "话")]).unwrap().text,
            "说的话，画画的画"
        );
        assert!(apply("我不同意", &[("不同意", "同意")]).is_none());
        assert!(apply("不要改 128", &[("不要", "请")]).is_none());
        assert!(apply("第2版", &[("第2版", "第3版")]).is_none());
    }
}
