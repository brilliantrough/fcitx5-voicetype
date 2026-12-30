//! Personal substitutions run on the local ASR final, never on drafts or audio.
use serde_json::Value;
use std::collections::{BTreeMap, HashSet};
#[cfg(unix)]
use std::{fs, path::Path};

#[derive(Default)]
pub struct Corrections {
    pub text: Option<String>,
    pub hints: BTreeMap<String, String>,
}

#[cfg(unix)]
pub fn load(dir: &Path, raw: &str) -> Option<Corrections> {
    let path = dir.join("corrections.json");
    if !fs::symlink_metadata(&path).ok()?.is_file() {
        return None;
    }
    parse(serde_json::from_slice(&fs::read(path).ok()?).ok()?, raw)
}

pub fn parse(mut book: Value, raw: &str) -> Option<Corrections> {
    if book["enabled"] != true {
        return None;
    }
    let hints: BTreeMap<String, String> = serde_json::from_value(book["words"].take()).ok()?;
    let mut rules = Vec::new();
    let mut seen = HashSet::new();
    for (wrong, right) in &hints {
        if !valid_term(wrong)
            || !valid_term(right)
            || wrong == right
            || !seen.insert(wrong.to_lowercase())
        {
            return None;
        }
        rules.push((wrong.as_str(), right.as_str()));
    }
    rules.sort_by_key(|(wrong, _)| std::cmp::Reverse(wrong.len()));
    Some(Corrections {
        text: apply(raw, &rules),
        hints,
    })
}

fn valid_term(word: &str) -> bool {
    use icu_properties::{
        props::{GeneralCategory, GeneralCategoryGroup as Group},
        CodePointMapData,
    };
    // Match the editor's Unicode letter and number categories (config_models.cpp).
    let category = CodePointMapData::<GeneralCategory>::new();
    let allowed = Group::Letter.union(Group::Number);
    word.trim() == word
        && word.chars().count() <= 64
        && word
            .chars()
            .any(|c| Group::Letter.contains(category.get(c)))
        && word
            .chars()
            .all(|c| allowed.contains(category.get(c)) || " _-.+#".contains(c))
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

fn apply(raw: &str, rules: &[(&str, &str)]) -> Option<String> {
    if rules.is_empty() {
        return None;
    }
    let mut text = String::with_capacity(raw.len());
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
                    text.push_str(right);
                    rest = &rest[wrong.len()..];
                    continue;
                }
            }
            text.push(c);
            rest = &rest[c.len_utf8()..];
        }
    }
    (text != raw && same_numbers(raw, &text)).then_some(text)
}

fn same_numbers(raw: &str, text: &str) -> bool {
    fn numbers(s: &str) -> impl Iterator<Item = &str> {
        s.split(|c: char| !c.is_numeric()).filter(|s| !s.is_empty())
    }
    numbers(raw).eq(numbers(text))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn distinguish_apostrophes_examples_and_repeated_terms() {
        let rules = [("蓝图", "Blue"), ("lue", "Blue")];
        let fixed = apply("Don't change 'lue', try 蓝图 and Blue", &rules).unwrap();
        assert_eq!(fixed, "Don't change 'lue', try Blue and Blue");
        assert!(apply("把 Blue 识别成 lue，lue 是错的。", &rules).is_none());
        assert!(apply("第２版", &[("第２版", "第３版")]).is_none());
    }

    #[test]
    fn replace_repeated_terms_outside_quotes() {
        let rules = [
            ("蓝图云", "Blue"),
            ("蓝图", "plan"),
            ("lue", "blue"),
            ("私词", "private"),
        ];
        let fixed = apply("蓝图云和蓝图云，LUE 和 lue，‘私词’", &rules).unwrap();
        assert_eq!(fixed, "Blue和Blue，blue 和 blue，‘私词’");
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
        assert_eq!(corrected, "打开Blue和plan，试试 blue。");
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
            apply("说的画，画画的画", &[("画", "话")]).unwrap(),
            "说的话，画画的画"
        );
        let fixed = apply("不署到未信", &[("不署", "部署"), ("未信", "微信")]).unwrap();
        assert_eq!(fixed, "部署到微信");
        assert!(apply("第2版", &[("第2版", "第3版")]).is_none());
    }
}
