// What HashiCorp's own reader, github.com/hashicorp/hcl/v2, makes of documents that are
// values alone: the reference of tests/conformance/hcl_values.json (D-144).
//
// Not built or run by any check; the file it wrote is what conformance.py reads. To
// write it anew, in a folder of its own:
//
//	go mod init hcldump && go get github.com/hashicorp/hcl/v2@v2.26.0
//	go run hcldump.go < texts > hcl_values.json
//
// `texts` has a document a line, each a JSON string. One that the reader refuses, or
// that has code in it, ends the run.
package main

import (
	"bufio"
	"encoding/json"
	"fmt"
	"math/big"
	"os"
	"strings"

	"github.com/hashicorp/hcl/v2"
	"github.com/hashicorp/hcl/v2/hclsyntax"
	"github.com/zclconf/go-cty/cty"
)

func fail(doc string, why any) {
	fmt.Fprintf(os.Stderr, "%v: %q\n", why, doc)
	os.Exit(1)
}

// A number as it was written: 1e3 is a real and 1000 an integer.
func number(v *big.Float, text string) any {
	if strings.ContainsAny(text, ".eE") {
		f, _ := v.Float64()
		s := fmt.Sprintf("%.17g", f)
		if !strings.ContainsAny(s, ".e") {
			s += ".0"
		}
		return json.RawMessage(s)
	}
	return json.RawMessage(v.Text('f', 0))
}

func literal(doc string, x *hclsyntax.LiteralValueExpr, minus bool) any {
	v := x.Val
	if v.IsNull() {
		return nil
	}
	switch v.Type() {
	case cty.String:
		return v.AsString()
	case cty.Bool:
		return v.True()
	case cty.Number:
		f := new(big.Float).Copy(v.AsBigFloat())
		if minus {
			f.Neg(f)
		}
		return number(f, string(x.Range().SliceBytes([]byte(doc))))
	}
	fail(doc, "a literal of another type")
	return nil
}

func value(doc string, e hclsyntax.Expression) any {
	switch x := e.(type) {
	case *hclsyntax.LiteralValueExpr:
		return literal(doc, x, false)
	case *hclsyntax.UnaryOpExpr:
		if l, ok := x.Val.(*hclsyntax.LiteralValueExpr); ok && x.Op == hclsyntax.OpNegate {
			return literal(doc, l, true)
		}
	case *hclsyntax.TemplateExpr:
		s := ""
		for _, p := range x.Parts {
			l, ok := p.(*hclsyntax.LiteralValueExpr)
			if !ok {
				fail(doc, "a template")
			}
			s += l.Val.AsString()
		}
		return s
	case *hclsyntax.TupleConsExpr:
		list := []any{}
		for _, y := range x.Exprs {
			list = append(list, value(doc, y))
		}
		return list
	case *hclsyntax.ObjectConsExpr:
		table := map[string]any{}
		for _, item := range x.Items {
			k, diags := item.KeyExpr.Value(nil)
			if diags.HasErrors() {
				fail(doc, diags)
			}
			table[k.AsString()] = value(doc, item.ValueExpr)
		}
		return table
	}
	fail(doc, fmt.Sprintf("%T", e))
	return nil
}

func body(doc string, b *hclsyntax.Body, into map[string]any) {
	for name, a := range b.Attributes {
		into[name] = value(doc, a.Expr)
	}
	for _, block := range b.Blocks {
		in := into
		for _, name := range append([]string{block.Type}, block.Labels...) {
			next, ok := in[name].(map[string]any)
			if !ok {
				next = map[string]any{}
				in[name] = next
			}
			in = next
		}
		body(doc, block.Body, in)
	}
}

func main() {
	type document struct {
		Text   string         `json:"text"`
		Values map[string]any `json:"values"`
	}
	out := struct {
		Reader    string     `json:"reader"`
		Documents []document `json:"documents"`
	}{Reader: "github.com/hashicorp/hcl/v2 v2.26.0, by scripts/check/hcldump.go"}
	in := bufio.NewScanner(os.Stdin)
	for in.Scan() {
		d := document{Values: map[string]any{}}
		if err := json.Unmarshal(in.Bytes(), &d.Text); err != nil {
			fail(in.Text(), err)
		}
		f, diags := hclsyntax.ParseConfig([]byte(d.Text), "document", hcl.InitialPos)
		if diags.HasErrors() {
			fail(d.Text, diags)
		}
		body(d.Text, f.Body.(*hclsyntax.Body), d.Values)
		out.Documents = append(out.Documents, d)
	}
	w := json.NewEncoder(os.Stdout)
	w.SetEscapeHTML(false)
	w.SetIndent("", " ")
	if err := w.Encode(out); err != nil {
		fail("", err)
	}
}
